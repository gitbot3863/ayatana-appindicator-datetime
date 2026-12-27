#include <ayatana/common/utils.h>
#include "actions.h"
#include "date-time.h"
#include "dbus-shared.h"

G_DEFINE_TYPE_WITH_PRIVATE (Actions, actions, G_TYPE_OBJECT)

static GVariant* createCalendarState (Actions *self)
{
    GPtrArray *lAppointments = NULL;

    if (self->pPrivate->cCallbacks.getCalendarAppointments != NULL)
    {
        lAppointments = self->pPrivate->cCallbacks.getCalendarAppointments (self->pPrivate->pUserData);
    }

    gboolean bDays[32] = {FALSE};

    for (guint nIndex = 0; lAppointments != NULL && nIndex < lAppointments->len; nIndex++)
    {
        Appointment *pAppointment = g_ptr_array_index (lAppointments, nIndex);

        if (pAppointment != NULL && pAppointment->pBegin != NULL)
        {
            gint nDay = datetime_get_day_of_month (pAppointment->pBegin);

            if (nDay > 0 && nDay < (gint) G_N_ELEMENTS (bDays))
            {
                bDays[nDay] = TRUE;
            }
        }
    }

    GVariantBuilder cDaysBuilder = {0};
    g_variant_builder_init (&cDaysBuilder, G_VARIANT_TYPE ("ai"));

    for (guint nIndex = 0; nIndex < G_N_ELEMENTS (bDays); nIndex++)
    {
        if (bDays[nIndex])
        {
            g_variant_builder_add (&cDaysBuilder, "i", (gint) nIndex);
        }
    }

    GVariantBuilder cStateBuilder = {0};
    g_variant_builder_init (&cStateBuilder, G_VARIANT_TYPE_VARDICT);
    GVariant *pValue = g_variant_builder_end (&cDaysBuilder);
    g_variant_builder_add (&cStateBuilder, "{sv}", "appointment-days", pValue);
    GDateTime *pMonth = NULL;

    if (self->pPrivate->cCallbacks.getCalendarMonth != NULL)
    {
        pMonth = self->pPrivate->cCallbacks.getCalendarMonth (self->pPrivate->pUserData);
    }

    gint64 nTime = 0;

    if (pMonth != NULL)
    {
        nTime = datetime_to_unix (pMonth);
    }

    pValue = g_variant_new_int64 (nTime);
    g_variant_builder_add (&cStateBuilder, "{sv}", "calendar-day", pValue);
    gboolean bShowWeekNumbers = FALSE;

    if (self->pPrivate->pSettings != NULL)
    {
        g_object_get (self->pPrivate->pSettings, SETTINGS_SHOW_WEEK_NUMBERS_S, &bShowWeekNumbers, NULL);
    }

    pValue = g_variant_new_boolean (bShowWeekNumbers);
    g_variant_builder_add (&cStateBuilder, "{sv}", "show-week-numbers", pValue);

    if (lAppointments != NULL)
    {
        g_ptr_array_unref (lAppointments);
    }

    if (pMonth != NULL)
    {
        g_date_time_unref (pMonth);
    }

    GVariant *pState = g_variant_builder_end (&cStateBuilder);

    return pState;
}

static void onAppointmentActivated (GSimpleAction *pAction G_GNUC_UNUSED, GVariant *pParameter, gpointer pUserData)
{
    Actions *self = ACTIONS (pUserData);

    if (pParameter == NULL || self->pPrivate->cCallbacks.openAppointment == NULL || self->pPrivate->cCallbacks.getUpcomingAppointments == NULL)
    {
        return;
    }

    const gchar *sUid = NULL;
    gint64 nUnixTime = 0;
    g_variant_get (pParameter, "(&sx)", &sUid, &nUnixTime);
    GPtrArray *lAppointments = self->pPrivate->cCallbacks.getUpcomingAppointments (self->pPrivate->pUserData);

    for (guint nIndex = 0; lAppointments != NULL && nIndex < lAppointments->len; nIndex++)
    {
        Appointment *pAppointment = g_ptr_array_index (lAppointments, nIndex);

        if (pAppointment != NULL && g_strcmp0 (pAppointment->sUid, sUid) == 0)
        {
            GDateTime *pDate = datetime_new_from_unix_local (nUnixTime);
            self->pPrivate->cCallbacks.openAppointment (self->pPrivate->pUserData, pAppointment, pDate);
            g_date_time_unref (pDate);

            break;
        }
    }

    if (lAppointments != NULL)
    {
        g_ptr_array_unref (lAppointments);
    }
}

static void onCalendarActivated (GSimpleAction *pAction G_GNUC_UNUSED, GVariant *pParameter, gpointer pUserData)
{
    Actions *self = ACTIONS (pUserData);

    if (self->pPrivate->cCallbacks.openCalendarApp != NULL)
    {
        gint64 nUnixTime = 0;

        if (pParameter != NULL)
        {
            gboolean bInt64 = g_variant_is_of_type (pParameter, G_VARIANT_TYPE_INT64);

            if (bInt64)
            {
                nUnixTime = g_variant_get_int64 (pParameter);
            }
        }

        GDateTime *pDate = NULL;

        if (nUnixTime != 0)
        {
            pDate = datetime_new_from_unix_local (nUnixTime);
        }
        else
        {
            GTimeZone *pTimezone = g_time_zone_new_local ();
            pDate = datetime_new_now (pTimezone);
            g_time_zone_unref (pTimezone);
        }

        self->pPrivate->cCallbacks.openCalendarApp (self->pPrivate->pUserData, pDate);
        g_date_time_unref (pDate);
    }
}

static void onSettingsActivated (GSimpleAction *pAction G_GNUC_UNUSED, GVariant *pParameter G_GNUC_UNUSED, gpointer pUserData)
{
    Actions *self = ACTIONS (pUserData);

    if (self->pPrivate->cCallbacks.openSettingsApp != NULL)
    {
        self->pPrivate->cCallbacks.openSettingsApp (self->pPrivate->pUserData);
    }
}

static void onSetLocation (GSimpleAction *pAction G_GNUC_UNUSED, GVariant *pParameter, gpointer pUserData)
{
    Actions *self = ACTIONS (pUserData);

    if (pParameter == NULL || self->pPrivate->cCallbacks.setLocation == NULL)
    {
        return;
    }

    const gchar *sTimezone = g_variant_get_string (pParameter, NULL);
    self->pPrivate->cCallbacks.setLocation (self->pPrivate->pUserData, sTimezone);
}

static void onCalendarDateActivated (GSimpleAction *pAction G_GNUC_UNUSED, GVariant *pState, gpointer pUserData)
{
    Actions *self = ACTIONS (pUserData);

    if (pState == NULL || self->pPrivate->cCallbacks.setCalendarDate == NULL)
    {
        return;
    }

    gint64 nUnixTime = g_variant_get_int64 (pState);
    g_return_if_fail (nUnixTime != 0);

    GDateTime *pDate = datetime_new_from_unix_local (nUnixTime);
    GTimeZone *pTimezone = g_date_time_get_timezone (pDate);
    GDateTime *pStartOfDay = datetime_start_of_day (pDate, pTimezone);
    self->pPrivate->cCallbacks.setCalendarDate (self->pPrivate->pUserData, pStartOfDay, FALSE);
    g_date_time_unref (pStartOfDay);
    g_date_time_unref (pDate);
}

static void onShowWeekNumbersChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    actionsUpdateCalendarState (ACTIONS (pUserData));
}

static void dispose (GObject *pObject)
{
    Actions *self = ACTIONS (pObject);

    if (self->pPrivate->pSettings != NULL && self->pPrivate->nShowWeekNumbersNotifyId != 0)
    {
        g_signal_handler_disconnect (self->pPrivate->pSettings, self->pPrivate->nShowWeekNumbersNotifyId);
        self->pPrivate->nShowWeekNumbersNotifyId = 0;
    }

    g_clear_object (&self->pPrivate->pActions);
    g_clear_object (&self->pPrivate->pSettings);

    G_OBJECT_CLASS (actions_parent_class)->dispose (pObject);
}

static void finalize (GObject *pObject)
{
    Actions *self = ACTIONS (pObject);

    if (self->pPrivate->pUserDataDestroy != NULL && self->pPrivate->pUserData != NULL)
    {
        self->pPrivate->pUserDataDestroy (self->pPrivate->pUserData);
    }

    G_OBJECT_CLASS (actions_parent_class)->finalize (pObject);
}

static void actions_class_init (ActionsClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->dispose = dispose;
    pObjectClass->finalize = finalize;
}

static void actions_init (Actions *self)
{
    self->pPrivate = actions_get_instance_private (self);
    self->pPrivate->pActions = g_simple_action_group_new ();
}

Actions* actions_new (Settings *pSettings, const ActionsCallbacks *pCallbacks, gpointer pUserData, GDestroyNotify pUserDataDestroy)
{
    Actions *self = g_object_new (ACTIONS_TYPE, NULL);

    GActionEntry cEntries[] =
    {
        {"open-appointment", onAppointmentActivated, "(sx)", NULL, NULL, {0}},
        {"open-calendar-app", onCalendarActivated, "x", NULL, NULL, {0}},
        {"open-settings-app", onSettingsActivated, NULL, NULL, NULL, {0}},
        {"set-location", onSetLocation, "s", NULL, NULL, {0}}
    };

    if (pSettings != NULL)
    {
        self->pPrivate->pSettings = g_object_ref (pSettings);
        self->pPrivate->nShowWeekNumbersNotifyId = g_signal_connect (pSettings, "notify::" SETTINGS_SHOW_WEEK_NUMBERS_S, G_CALLBACK (onShowWeekNumbersChanged), self);
    }

    if (pCallbacks != NULL)
    {
        self->pPrivate->cCallbacks = *pCallbacks;
    }

    self->pPrivate->pUserData = pUserData;
    self->pPrivate->pUserDataDestroy = pUserDataDestroy;

    g_action_map_add_action_entries (G_ACTION_MAP (self->pPrivate->pActions), cEntries, G_N_ELEMENTS (cEntries), self);

    GVariant *pState = createCalendarState (self);
    GSimpleAction *pAction = g_simple_action_new_stateful ("calendar", G_VARIANT_TYPE_INT64, pState);
    g_signal_connect (pAction, "activate", G_CALLBACK (onCalendarDateActivated), self);
    g_action_map_add_action (G_ACTION_MAP (self->pPrivate->pActions), G_ACTION (pAction));
    g_object_unref (pAction);

    return self;
}

GActionGroup* actionsGetActionGroup (Actions *self)
{
    g_return_val_if_fail (IS_ACTIONS (self), NULL);

    return G_ACTION_GROUP (self->pPrivate->pActions);
}

void actionsUpdateCalendarState (Actions *self)
{
    g_return_if_fail (IS_ACTIONS (self));

    GVariant *pState = createCalendarState (self);
    g_action_group_change_action_state (G_ACTION_GROUP (self->pPrivate->pActions), "calendar", pState);
}

gboolean actionsHasCalendarApp (void)
{
    static gsize nHaveCalendar = 0;
    gboolean bEnter = g_once_init_enter (&nHaveCalendar);

    if (bEnter)
    {
        gchar *sExecutable = g_find_program_in_path ("evolution");
        gsize nResult = sExecutable != NULL ? 2 : 1;
        g_free (sExecutable);
        g_once_init_leave (&nHaveCalendar, nResult);
    }

    return nHaveCalendar == 2;
}

gchar* actionsOpenCalendarApp (GDateTime *pDate)
{
    g_return_val_if_fail (pDate != NULL, NULL);

    GTimeZone *pTimezone = g_date_time_get_timezone (pDate);
    GDateTime *pStartOfDay = datetime_start_of_day (pDate, pTimezone);
    GDateTime *pUtc = datetime_to_timezone (pStartOfDay, "UTC");
    gchar *sCommand = datetime_format (pUtc, "evolution \"calendar:///?startdate=%Y%m%dT%H%M%SZ\"");
    ayatana_common_utils_execute_command (sCommand);

    g_date_time_unref (pUtc);
    g_date_time_unref (pStartOfDay);

    return sCommand;
}

gchar* actionsOpenSettingsApp (void)
{
    gboolean bMate = ayatana_common_utils_is_mate ();
    const gchar *sCommand = bMate ? "mate-time-admin" : "gnome-control-center datetime";

    ayatana_common_utils_execute_command (sCommand);

    return g_strdup (sCommand);
}

typedef struct
{
    gchar *sTimezone;
}
SetLocationData;

static void setLocationDataFree (SetLocationData *pData)
{
    g_free (pData->sTimezone);
    g_free (pData);
}

static void onSetTimezoneResponse (GObject *pObject, GAsyncResult *pResult, gpointer pUserData)
{
    SetLocationData *pData = pUserData;
    GError *pError = NULL;
    GVariant *pResponse = g_dbus_proxy_call_finish (G_DBUS_PROXY (pObject), pResult, &pError);

    if (pError != NULL)
    {
        gboolean bCancelled = g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED);

        if (!bCancelled)
        {
            g_warning ("Could not set new timezone: %s", pError->message);
        }

        g_error_free (pError);
    }
    else
    {
        g_clear_pointer (&pResponse, g_variant_unref);
    }

    setLocationDataFree (pData);
}

static void onTimedateProxyReady (GObject *pObject G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
{
    SetLocationData *pData = pUserData;
    GError *pError = NULL;
    GDBusProxy *pProxy = g_dbus_proxy_new_for_bus_finish (pResult, &pError);

    if (pError != NULL)
    {
        gboolean bCancelled = g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED);

        if (!bCancelled)
        {
            g_warning ("Could not grab DBus proxy for timedated: %s", pError->message);
        }

        g_error_free (pError);
        setLocationDataFree (pData);

        return;
    }

    GVariant *pTimezone = g_variant_new ("(sb)", pData->sTimezone, TRUE);
    g_dbus_proxy_call (pProxy, BUS_TIMEDATE1_METHOD_SET_TIMEZONE, pTimezone, G_DBUS_CALL_FLAGS_NONE, -1, NULL, onSetTimezoneResponse, pData);
    g_object_unref (pProxy);
}

void actionsSetLocation (const gchar *sTimezone)
{
    g_return_if_fail (sTimezone != NULL && *sTimezone != '\0');

    SetLocationData *pData = g_new0 (SetLocationData, 1);
    pData->sTimezone = g_strdup (sTimezone);

    g_dbus_proxy_new_for_bus (G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, NULL, BUS_TIMEDATE1_BUSNAME, BUS_TIMEDATE1_ADDR, BUS_TIMEDATE1_IFACE, NULL, onTimedateProxyReady, pData);
}
