#include <glib-unix.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <errno.h>
#include <stdint.h>
#include "clock.h"
#include "date-time.h"
#include "timezone.h"

G_DEFINE_TYPE_WITH_PRIVATE (Clock, clock, G_TYPE_OBJECT)

typedef struct
{
    GWeakRef cObject;
}
WeakObject;

enum
{
    SIGNAL_MINUTE_CHANGED,
    SIGNAL_DATE_CHANGED,
    N_SIGNALS
};

static guint m_lSignals[N_SIGNALS];
static gboolean onTimerFd (gint fd, GIOCondition condition, gpointer pUserData);

static WeakObject* weakObjectNew (GObject *pObject)
{
    WeakObject *pWeakObject = g_new0 (WeakObject, 1);

    g_weak_ref_init (&pWeakObject->cObject, pObject);

    return pWeakObject;
}

static GObject* weakObjectGet (gpointer pUserData)
{
    WeakObject *pWeakObject = pUserData;

    return g_weak_ref_get (&pWeakObject->cObject);
}

static void weakObjectFree (gpointer pUserData)
{
    WeakObject *pWeakObject = pUserData;

    g_weak_ref_clear (&pWeakObject->cObject);
    g_free (pWeakObject);
}

static void emitMinuteChanged (Clock *self)
{
    g_signal_emit (self, m_lSignals[SIGNAL_MINUTE_CHANGED], 0);
}

static void unsetTimer (Clock *self)
{
    if (self->pPrivate->nTimerSourceId != 0)
    {
        g_source_remove (self->pPrivate->nTimerSourceId);
        self->pPrivate->nTimerSourceId = 0;
    }

    if (self->pPrivate->nTimerFd != -1)
    {
        close (self->pPrivate->nTimerFd);
        self->pPrivate->nTimerFd = -1;
    }
}

static void resetTimer (Clock *self)
{
    unsetTimer (self);

    self->pPrivate->nTimerFd = timerfd_create (CLOCK_REALTIME, 0);

    if (self->pPrivate->nTimerFd == -1)
    {
        const gchar *sError = g_strerror (errno);
        g_error ("unable to create realtime timer: %s", sError);
    }

    GDateTime *pNow = clockGetLocaltime (self);
    GDateTime *pNext = g_date_time_add_minutes (pNow, 1);
    g_date_time_unref (pNow);
    gdouble fSeconds = g_date_time_get_seconds (pNext);
    g_date_time_unref (pNext);
    GDateTime *pStartOfNext = g_date_time_add_seconds (pNext, -fSeconds);
    struct itimerspec cTimerValue = {0};
    cTimerValue.it_value.tv_sec = g_date_time_to_unix (pStartOfNext);
    g_date_time_unref (pStartOfNext);
    cTimerValue.it_value.tv_nsec = 0;
    cTimerValue.it_interval.tv_sec = 60;
    cTimerValue.it_interval.tv_nsec = 0;
    gint nResult = timerfd_settime (self->pPrivate->nTimerFd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &cTimerValue, NULL);

    if (nResult == -1)
    {
        const gchar *sError = g_strerror (errno);
        g_error ("timerfd_settime failed: %s", sError);
    }

    self->pPrivate->nTimerSourceId = g_unix_fd_add (self->pPrivate->nTimerFd, G_IO_IN | G_IO_HUP | G_IO_ERR, onTimerFd, self);
}

static void refresh (Clock *self)
{
    GDateTime *pNow = clockGetLocaltime (self);
    gboolean bMinute = datetime_is_same_minute (self->pPrivate->pPreviousDateTime, pNow);

    if (self->pPrivate->pPreviousDateTime == NULL || !bMinute)
    {
        emitMinuteChanged (self);
    }

    gboolean bDay = datetime_is_same_day (self->pPrivate->pPreviousDateTime, pNow);

    if (self->pPrivate->pPreviousDateTime == NULL || !bDay)
    {
        g_signal_emit (self, m_lSignals[SIGNAL_DATE_CHANGED], 0);
    }

    g_clear_pointer (&self->pPrivate->pPreviousDateTime, g_date_time_unref);
    self->pPrivate->pPreviousDateTime = pNow;
}

static gboolean onTimerFd (gint nFd, GIOCondition eCondition, gpointer pUserData)
{
    Clock *self = CLOCK (pUserData);
    ssize_t nBytes = 0;
    uint64_t nInterrupts = 0;

    if (eCondition & G_IO_IN)
    {
        nBytes = read (nFd, &nInterrupts, sizeof (uint64_t));
    }

    if (nInterrupts == 0 || nBytes != sizeof (uint64_t))
    {
        GDateTime *pNow = clockGetLocaltime (self);
        gchar *sNow = g_date_time_format (pNow, "%F %T");

        g_debug ("%s triggered at %s.%06d by GIOCondition %d, read %zd bytes, found %zu interrupts", G_STRFUNC, sNow, g_date_time_get_microsecond (pNow), (gint) eCondition, nBytes, (gsize) nInterrupts);

        g_free (sNow);
        g_date_time_unref (pNow);

        resetTimer (self);
    }

    refresh (self);

    return G_SOURCE_CONTINUE;
}

static void setTimezone (Clock *self)
{
    if (self->pPrivate->pTimezoneProvider == NULL)
    {
        return;
    }

    gchar *sTimezone = NULL;
    g_object_get (self->pPrivate->pTimezoneProvider, "timezone", &sTimezone, NULL);
    GTimeZone *pTimezone = g_time_zone_new_identifier (sTimezone != NULL ? sTimezone : "");

    if (pTimezone == NULL)
    {
        pTimezone = g_time_zone_new_utc ();
    }

    g_clear_pointer (&self->pPrivate->pTimezone, g_time_zone_unref);
    self->pPrivate->pTimezone = pTimezone;

    g_free (sTimezone);

    emitMinuteChanged (self);
}

static void onTimezoneChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    setTimezone (CLOCK (pUserData));
}

static void unsubscribeLogin1 (Clock *self)
{
    if (self->pPrivate->pLogin1Connection != NULL && self->pPrivate->nLogin1SubscriptionId != 0)
    {
        g_dbus_connection_signal_unsubscribe (self->pPrivate->pLogin1Connection, self->pPrivate->nLogin1SubscriptionId);
        self->pPrivate->nLogin1SubscriptionId = 0;
    }

    g_clear_object (&self->pPrivate->pLogin1Connection);
}

static void onPrepareForSleep (GDBusConnection *pConnection G_GNUC_UNUSED, const gchar *sSenderName G_GNUC_UNUSED, const gchar *sObjectPath G_GNUC_UNUSED, const gchar *sInterfaceName G_GNUC_UNUSED, const gchar *sSignalName G_GNUC_UNUSED, GVariant *pParameters G_GNUC_UNUSED, gpointer pUserData)
{
    Clock *self = CLOCK (weakObjectGet (pUserData));

    if (self != NULL)
    {
        g_debug ("Firing clock.minute-changed due to PrepareForSleep");
        emitMinuteChanged (self);
        g_object_unref (self);
    }
}

static void onLogin1Appeared (GDBusConnection *pConnection, const gchar *name G_GNUC_UNUSED, const gchar *sNameOwner, gpointer pUserData)
{
    Clock *self = CLOCK (weakObjectGet (pUserData));

    if (self == NULL)
    {
        return;
    }

    unsubscribeLogin1 (self);
    self->pPrivate->pLogin1Connection = g_object_ref (pConnection);
    WeakObject *pObject = weakObjectNew (G_OBJECT (self));
    self->pPrivate->nLogin1SubscriptionId = g_dbus_connection_signal_subscribe (pConnection, sNameOwner, "org.freedesktop.login1.Manager", "PrepareForSleep", "/org/freedesktop/login1", NULL, G_DBUS_SIGNAL_FLAGS_NONE, onPrepareForSleep, pObject, weakObjectFree);

    g_object_unref (self);
}

static void onLogin1Vanished (GDBusConnection *pConnection G_GNUC_UNUSED, const gchar *name G_GNUC_UNUSED, gpointer pUserData)
{
    Clock *self = CLOCK (weakObjectGet (pUserData));

    if (self != NULL)
    {
        unsubscribeLogin1 (self);
        g_object_unref (self);
    }
}

static void onSystemBusReady (GObject *pSourceObject G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
{
    WeakObject *pWeakObject = pUserData;
    Clock *self = CLOCK (weakObjectGet (pWeakObject));
    GError *pError = NULL;
    GDBusConnection *pBus = g_bus_get_finish (pResult, &pError);

    if (pBus != NULL)
    {
        if (self != NULL)
        {
            WeakObject *pObject = weakObjectNew (G_OBJECT (self));
            self->pPrivate->nLogin1WatchId = g_bus_watch_name_on_connection (pBus, "org.freedesktop.login1", G_BUS_NAME_WATCHER_FLAGS_NONE, onLogin1Appeared, onLogin1Vanished, pObject, weakObjectFree);
        }

        g_object_unref (pBus);
    }
    else if (pError != NULL)
    {
        gboolean bCancelled = g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED);

        if (!bCancelled)
        {
            g_warning ("%s Couldn't get system bus: %s", G_STRLOC, pError->message);
        }

        g_error_free (pError);
    }

    g_clear_object (&self);
    weakObjectFree (pWeakObject);
}

static void dispose (GObject *pObject)
{
    Clock *self = CLOCK (pObject);

    if (self->pPrivate->pCancellable != NULL)
    {
        g_cancellable_cancel (self->pPrivate->pCancellable);
    }

    if (self->pPrivate->nLogin1WatchId != 0)
    {
        g_bus_unwatch_name (self->pPrivate->nLogin1WatchId);
        self->pPrivate->nLogin1WatchId = 0;
    }

    unsubscribeLogin1 (self);
    unsetTimer (self);

    if (self->pPrivate->pTimezoneProvider != NULL && self->pPrivate->nTimezoneNotifyId != 0)
    {
        g_signal_handler_disconnect (self->pPrivate->pTimezoneProvider, self->pPrivate->nTimezoneNotifyId);
        self->pPrivate->nTimezoneNotifyId = 0;
    }

    g_clear_object (&self->pPrivate->pTimezoneProvider);
    g_clear_object (&self->pPrivate->pCancellable);

    G_OBJECT_CLASS (clock_parent_class)->dispose (pObject);
}

static void finalize (GObject *pObject)
{
    Clock *self = CLOCK (pObject);

    g_clear_pointer (&self->pPrivate->pTimezone, g_time_zone_unref);
    g_clear_pointer (&self->pPrivate->pPreviousDateTime, g_date_time_unref);

    G_OBJECT_CLASS (clock_parent_class)->finalize (pObject);
}

static void clock_class_init (ClockClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->dispose = dispose;
    pObjectClass->finalize = finalize;

    m_lSignals[SIGNAL_MINUTE_CHANGED] = g_signal_new ("minute-changed", G_TYPE_FROM_CLASS (pClass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
    m_lSignals[SIGNAL_DATE_CHANGED] = g_signal_new ("date-changed", G_TYPE_FROM_CLASS (pClass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void clock_init (Clock *self)
{
    self->pPrivate = clock_get_instance_private (self);
    self->pPrivate->pTimezone = g_time_zone_new_local ();
    self->pPrivate->nTimerFd = -1;
    self->pPrivate->pCancellable = g_cancellable_new ();
}

Clock* clock_new (DatetimeTimezone *pTimezone)
{
    g_return_val_if_fail (pTimezone == NULL || DATETIME_IS_TIMEZONE (pTimezone), NULL);

    Clock *self = g_object_new (CLOCK_TYPE, NULL);

    if (pTimezone != NULL)
    {
        self->pPrivate->pTimezoneProvider = g_object_ref (pTimezone);
        self->pPrivate->nTimezoneNotifyId = g_signal_connect (pTimezone, "notify::timezone", G_CALLBACK (onTimezoneChanged), self);
        setTimezone (self);
    }

    resetTimer (self);
    refresh (self);

    WeakObject *pObject = weakObjectNew (G_OBJECT (self));
    g_bus_get (G_BUS_TYPE_SYSTEM, self->pPrivate->pCancellable, onSystemBusReady, pObject);

    return self;
}

GDateTime* clockGetLocaltime (Clock *self)
{
    g_return_val_if_fail (IS_CLOCK (self), NULL);

    GDateTime *pDateTime = g_date_time_new_now (self->pPrivate->pTimezone);

    return pDateTime;
}
