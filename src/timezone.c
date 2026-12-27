#include "timezone.h"

#include "dbus-shared.h"

typedef struct
{
    GWeakRef cObject;
}
WeakObject;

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

/******************************************************************************
 * DatetimeTimezone
 *****************************************************************************/

typedef struct
{
    gchar *sTimezone;
}
DatetimeTimezonePrivate;

struct _DatetimeTimezone
{
    GObject cParent;
    DatetimeTimezonePrivate *pPrivate;
};

enum
{
    PROP_TIMEZONE_0,
    PROP_TIMEZONE,
    N_TIMEZONE_PROPERTIES
};

static GParamSpec *g_pTimezoneProperties[N_TIMEZONE_PROPERTIES];

G_DEFINE_TYPE_WITH_PRIVATE (DatetimeTimezone, datetimeTimezone, G_TYPE_OBJECT)

static void datetime_timezone_get_property (GObject *pObject, guint nPropertyId, GValue *pValue, GParamSpec *pParamSpec)
{
    DatetimeTimezone *pTimezone = DATETIME_TIMEZONE (pObject);
    DatetimeTimezonePrivate *pPrivate = pTimezone->pPrivate;

    switch (nPropertyId)
    {
    case PROP_TIMEZONE:
        g_value_set_string (pValue, pPrivate->sTimezone);

        break;

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

        break;
    }
}

static void datetime_timezone_set_property (GObject *pObject, guint nPropertyId, const GValue *pValue, GParamSpec *pParamSpec)
{
    DatetimeTimezone *pTimezone = DATETIME_TIMEZONE (pObject);
    DatetimeTimezonePrivate *pPrivate = pTimezone->pPrivate;

    switch (nPropertyId)
    {
    case PROP_TIMEZONE:
    {
        const gchar *sTimezone = g_value_get_string (pValue);

        if (g_strcmp0 (pPrivate->sTimezone, sTimezone) != 0)
        {
            g_free (pPrivate->sTimezone);
            pPrivate->sTimezone = g_strdup (sTimezone);
            g_object_notify_by_pspec (pObject, g_pTimezoneProperties[PROP_TIMEZONE]);
        }
        break;
    }

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

        break;
    }
}

static void datetime_timezone_finalize (GObject *pObject)
{
    DatetimeTimezone *pTimezone = DATETIME_TIMEZONE (pObject);
    DatetimeTimezonePrivate *pPrivate = pTimezone->pPrivate;

    g_clear_pointer (&pPrivate->sTimezone, g_free);

    G_OBJECT_CLASS (datetimeTimezone_parent_class)->finalize (pObject);
}

static void datetimeTimezone_class_init (DatetimeTimezoneClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->get_property = datetime_timezone_get_property;
    pObjectClass->set_property = datetime_timezone_set_property;
    pObjectClass->finalize = datetime_timezone_finalize;

    g_pTimezoneProperties[PROP_TIMEZONE] = g_param_spec_string ("timezone",
                                                               "Timezone",
                                                               "The timezone identifier",
                                                               "",
                                                               G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (pObjectClass, N_TIMEZONE_PROPERTIES, g_pTimezoneProperties);
}

static void datetimeTimezone_init (DatetimeTimezone *pTimezone)
{
    pTimezone->pPrivate = datetimeTimezone_get_instance_private (pTimezone);
    DatetimeTimezonePrivate *pPrivate = pTimezone->pPrivate;

    pPrivate->sTimezone = g_strdup ("");
}

DatetimeTimezone* datetime_timezone_new (void)
{
    return g_object_new (DATETIME_TYPE_TIMEZONE, NULL);
}

/******************************************************************************
 * DatetimeTimedatedTimezone
 *****************************************************************************/

typedef struct
{
    GDBusConnection *pConnection;
    GCancellable *pCancellable;
    guint nWatcherId;
    guint nSignalSubscriptionId;
}
DatetimeTimedatedTimezonePrivate;

struct _DatetimeTimedatedTimezone
{
    DatetimeTimezone cParent;
    DatetimeTimedatedTimezonePrivate *pPrivate;
};

G_DEFINE_TYPE_WITH_PRIVATE (DatetimeTimedatedTimezone, datetimeTimedatedTimezone, DATETIME_TYPE_TIMEZONE)

static void timedatedTimezoneSetTimezone (DatetimeTimedatedTimezone *pTimezone, const gchar *sTimezone)
{
    g_return_if_fail (sTimezone != NULL && *sTimezone != '\0');

    g_debug ("set timezone: '%s'", sTimezone);
    g_object_set (pTimezone, "timezone", sTimezone, NULL);
}

static void timedatedTimezoneOnGetTimezoneReady (GObject *pSource, GAsyncResult *pAsyncResult, gpointer pUserData)
{
    DatetimeTimedatedTimezone *pTimezone = DATETIME_TIMEDATED_TIMEZONE (weakObjectGet (pUserData));
    GError *pError = NULL;
    GVariant *pResult = g_dbus_connection_call_finish (G_DBUS_CONNECTION (pSource), pAsyncResult, &pError);

    if (pError != NULL)
    {
        if (!g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED))
            g_warning ("%s Couldn't get timezone: %s", G_STRLOC, pError->message);

        g_error_free (pError);
    }
    else if (pResult != NULL && pTimezone != NULL)
    {
        GVariant *pTimezoneValue = NULL;
        const gchar *sTimezone = NULL;

        g_variant_get (pResult, "(v)", &pTimezoneValue);
        sTimezone = g_variant_get_string (pTimezoneValue, NULL);

        if (sTimezone != NULL)
            timedatedTimezoneSetTimezone (pTimezone, sTimezone);

        else
            g_warning ("%s no timezone found", G_STRLOC);

        g_variant_unref (pTimezoneValue);
    }

    g_clear_pointer (&pResult, g_variant_unref);
    g_clear_object (&pTimezone);
    weakObjectFree (pUserData);
}

static void timedatedTimezoneAskForTimezone (DatetimeTimedatedTimezone *pTimezone)
{
    DatetimeTimedatedTimezonePrivate *pPrivate = pTimezone->pPrivate;

    g_dbus_connection_call (pPrivate->pConnection,
                            BUS_TIMEDATE1_BUSNAME,
                            BUS_TIMEDATE1_ADDR,
                            BUS_PROPERTIES_IFACE,
                            BUS_PROPERTIES_METHOD_GET,
                            g_variant_new ("(ss)", BUS_TIMEDATE1_IFACE, BUS_TIMEDATE1_PROPERTY_TIMEZONE),
                            G_VARIANT_TYPE ("(v)"),
                            G_DBUS_CALL_FLAGS_NONE,
                            -1,
                            pPrivate->pCancellable,
                            timedatedTimezoneOnGetTimezoneReady,
                            weakObjectNew (G_OBJECT (pTimezone)));
}

static void timedatedTimezoneOnAppeared (GDBusConnection *pConnection G_GNUC_UNUSED, const gchar *sName, const gchar *sNameOwner G_GNUC_UNUSED, gpointer pUserData)
{
    DatetimeTimedatedTimezone *pTimezone = DATETIME_TIMEDATED_TIMEZONE (weakObjectGet (pUserData));
    g_debug ("%s appeared on bus", sName);

    if (pTimezone != NULL)
    {
        timedatedTimezoneAskForTimezone (pTimezone);
        g_object_unref (pTimezone);
    }
}

static void timedatedTimezoneOnVanished (GDBusConnection *pConnection G_GNUC_UNUSED, const gchar *name, gpointer pUserData G_GNUC_UNUSED)
{
    g_debug ("%s not present on bus", name);
}

static void timedatedTimezoneOnPropertiesChanged (GDBusConnection *pConnection G_GNUC_UNUSED, const gchar *sSenderName G_GNUC_UNUSED, const gchar *sObjectPath G_GNUC_UNUSED, const gchar *sInterfaceName G_GNUC_UNUSED, const gchar *sSignalName G_GNUC_UNUSED, GVariant *pParameters, gpointer pUserData)
{
    DatetimeTimedatedTimezone *pTimezone = DATETIME_TIMEDATED_TIMEZONE (weakObjectGet (pUserData));
    GVariant *pChangedProperties = NULL;
    gchar **lInvalidatedProperties = NULL;
    gchar *sInterface = NULL;
    const gchar *sTimezone = NULL;

    if (pTimezone == NULL)
        return;

    g_variant_get (pParameters, "(s@a{sv}^as)", &sInterface, &pChangedProperties, &lInvalidatedProperties);

    if (g_strcmp0 (sInterface, BUS_TIMEDATE1_IFACE) == 0 &&
        g_variant_lookup (pChangedProperties, BUS_TIMEDATE1_PROPERTY_TIMEZONE, "&s", &sTimezone))
    {
        timedatedTimezoneSetTimezone (pTimezone, sTimezone);
    }
    else if (g_strcmp0 (sInterface, BUS_TIMEDATE1_IFACE) == 0 &&
             g_strv_contains ((const gchar * const *) lInvalidatedProperties, BUS_TIMEDATE1_PROPERTY_TIMEZONE))
    {
        timedatedTimezoneAskForTimezone (pTimezone);
    }

    g_free (sInterface);
    g_variant_unref (pChangedProperties);
    g_strfreev (lInvalidatedProperties);
    g_object_unref (pTimezone);
}

static void datetimeTimedatedTimezone_dispose (GObject *pObject)
{
    DatetimeTimedatedTimezone *pTimezone = DATETIME_TIMEDATED_TIMEZONE (pObject);
    DatetimeTimedatedTimezonePrivate *pPrivate = pTimezone->pPrivate;

    if (pPrivate->pCancellable != NULL)
        g_cancellable_cancel (pPrivate->pCancellable);

    if (pPrivate->pConnection != NULL && pPrivate->nSignalSubscriptionId != 0)
    {
        g_dbus_connection_signal_unsubscribe (pPrivate->pConnection, pPrivate->nSignalSubscriptionId);
        pPrivate->nSignalSubscriptionId = 0;
    }

    if (pPrivate->nWatcherId != 0)
    {
        g_bus_unwatch_name (pPrivate->nWatcherId);
        pPrivate->nWatcherId = 0;
    }

    g_clear_object (&pPrivate->pConnection);

    G_OBJECT_CLASS (datetimeTimedatedTimezone_parent_class)->dispose (pObject);
}

static void datetimeTimedatedTimezone_finalize (GObject *pObject)
{
    DatetimeTimedatedTimezone *pTimezone = DATETIME_TIMEDATED_TIMEZONE (pObject);
    DatetimeTimedatedTimezonePrivate *pPrivate = pTimezone->pPrivate;

    g_clear_object (&pPrivate->pCancellable);

    G_OBJECT_CLASS (datetimeTimedatedTimezone_parent_class)->finalize (pObject);
}

static void datetimeTimedatedTimezone_class_init (DatetimeTimedatedTimezoneClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->dispose = datetimeTimedatedTimezone_dispose;
    pObjectClass->finalize = datetimeTimedatedTimezone_finalize;
}

static void datetimeTimedatedTimezone_init (DatetimeTimedatedTimezone *pTimezone)
{
    pTimezone->pPrivate = datetimeTimedatedTimezone_get_instance_private (pTimezone);
    DatetimeTimedatedTimezonePrivate *pPrivate = pTimezone->pPrivate;

    pPrivate->pCancellable = g_cancellable_new ();
    g_object_set (pTimezone, "timezone", "Etc/Utc", NULL);
}

DatetimeTimedatedTimezone* datetime_timedated_timezone_new (GDBusConnection *pConnection)
{
    DatetimeTimedatedTimezone *pTimezone;
    DatetimeTimedatedTimezonePrivate *pPrivate;

    g_return_val_if_fail (G_IS_DBUS_CONNECTION (pConnection), NULL);

    pTimezone = g_object_new (DATETIME_TYPE_TIMEDATED_TIMEZONE, NULL);
    pPrivate = pTimezone->pPrivate;
    pPrivate->pConnection = g_object_ref (pConnection);

    pPrivate->nWatcherId = g_bus_watch_name_on_connection (pPrivate->pConnection,
                                                           BUS_TIMEDATE1_BUSNAME,
                                                           G_BUS_NAME_WATCHER_FLAGS_AUTO_START,
                                                           timedatedTimezoneOnAppeared,
                                                           timedatedTimezoneOnVanished,
                                                           weakObjectNew (G_OBJECT (pTimezone)),
                                                           weakObjectFree);

    pPrivate->nSignalSubscriptionId = g_dbus_connection_signal_subscribe (pPrivate->pConnection,
                                                                           BUS_TIMEDATE1_IFACE,
                                                                           BUS_PROPERTIES_IFACE,
                                                                           BUS_PROPERTIES_SIGNAL_CHANGED,
                                                                           BUS_TIMEDATE1_ADDR,
                                                                           NULL,
                                                                           G_DBUS_SIGNAL_FLAGS_NONE,
                                                                           timedatedTimezoneOnPropertiesChanged,
                                                                           weakObjectNew (G_OBJECT (pTimezone)),
                                                                           weakObjectFree);

    return pTimezone;
}

