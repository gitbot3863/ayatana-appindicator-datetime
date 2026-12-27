#include "locations.h"

#include <string.h>

struct _DatetimeLocation
{
    gchar *sTimezone;
    gchar *sName;
    gint64 nOffset;
};

typedef struct
{
    GPtrArray *lItems;
    Settings *pSettings;
}
DatetimeLocationsPrivate;

struct _DatetimeLocations
{
    GObject cParent;
    DatetimeLocationsPrivate *pPrivate;
};

enum
{
    PROP_0,
    PROP_ITEMS,
    N_PROPERTIES
};

static GParamSpec *g_pProperties[N_PROPERTIES];

G_DEFINE_TYPE (DatetimeLocations, datetimeLocations, G_TYPE_OBJECT)

DatetimeLocation* datetime_location_new (const gchar *sTimezone, const gchar *sName)
{
    GTimeZone *pTimezone = NULL;
    GDateTime *pNow = NULL;
    DatetimeLocation *pLocation = NULL;

    g_return_val_if_fail (sTimezone != NULL && *sTimezone != '\0', NULL);

    pTimezone = g_time_zone_new_identifier (sTimezone);

    if (pTimezone == NULL)
        return NULL;

    pNow = g_date_time_new_now (pTimezone);

    if (pNow == NULL)
    {
        g_time_zone_unref (pTimezone);

        return NULL;
    }

    pLocation = g_new0 (DatetimeLocation, 1);
    pLocation->sTimezone = g_strdup (sTimezone);
    pLocation->sName = g_strdup (sName != NULL && *sName != '\0' ? sName : sTimezone);
    pLocation->nOffset = g_date_time_get_utc_offset (pNow);

    g_date_time_unref (pNow);
    g_time_zone_unref (pTimezone);

    return pLocation;
}

DatetimeLocation* datetime_location_copy (const DatetimeLocation *pLocation)
{
    DatetimeLocation *pCopy = NULL;

    g_return_val_if_fail (pLocation != NULL, NULL);

    pCopy = g_new0 (DatetimeLocation, 1);
    pCopy->sTimezone = g_strdup (pLocation->sTimezone);
    pCopy->sName = g_strdup (pLocation->sName);
    pCopy->nOffset = pLocation->nOffset;

    return pCopy;
}

void datetime_location_free (DatetimeLocation *pLocation)
{
    if (pLocation == NULL)
        return;

    g_free (pLocation->sTimezone);
    g_free (pLocation->sName);
    g_free (pLocation);
}

gboolean datetime_location_equal (const DatetimeLocation *pFirst, const DatetimeLocation *pSecond)
{
    if (pFirst == pSecond)
        return TRUE;

    if (pFirst == NULL || pSecond == NULL)
        return FALSE;

    return g_strcmp0 (pFirst->sTimezone, pSecond->sTimezone) == 0
        && g_strcmp0 (pFirst->sName, pSecond->sName) == 0
        && pFirst->nOffset == pSecond->nOffset;
}

const gchar* datetime_location_get_timezone (const DatetimeLocation *pLocation)
{
    g_return_val_if_fail (pLocation != NULL, NULL);

    return pLocation->sTimezone;
}

const gchar* datetime_location_get_name (const DatetimeLocation *pLocation)
{
    g_return_val_if_fail (pLocation != NULL, NULL);

    return pLocation->sName;
}

gint64 datetime_location_get_offset (const DatetimeLocation *pLocation)
{
    g_return_val_if_fail (pLocation != NULL, 0);

    return pLocation->nOffset;
}

static void datetime_locations_get_property (GObject *pObject, guint nPropertyId, GValue *pValue, GParamSpec *pParamSpec)
{
    DatetimeLocations *pLocations = DATETIME_LOCATIONS (pObject);

    switch (nPropertyId)
    {
    case PROP_ITEMS:
        g_value_set_boxed (pValue, pLocations->pPrivate->lItems);

        break;

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

        break;
    }
}

static void datetime_locations_finalize (GObject *pObject)
{
    DatetimeLocations *pLocations = DATETIME_LOCATIONS (pObject);
    DatetimeLocationsPrivate *pPrivate = pLocations->pPrivate;

    g_clear_pointer (&pPrivate->lItems, g_ptr_array_unref);
    g_clear_object (&pPrivate->pSettings);
    g_clear_pointer (&pLocations->pPrivate, g_free);

    G_OBJECT_CLASS (datetimeLocations_parent_class)->finalize (pObject);
}

static void datetimeLocations_class_init (DatetimeLocationsClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->get_property = datetime_locations_get_property;
    pObjectClass->finalize = datetime_locations_finalize;

    g_pProperties[PROP_ITEMS] = g_param_spec_boxed ("items",
                                                 "Locations",
                                                 "The ordered locations to display",
                                                 G_TYPE_PTR_ARRAY,
                                                 G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (pObjectClass, N_PROPERTIES, g_pProperties);
}

static void datetimeLocations_init (DatetimeLocations *pLocations)
{
    pLocations->pPrivate = g_new0 (DatetimeLocationsPrivate, 1);
    pLocations->pPrivate->lItems = g_ptr_array_new_with_free_func ((GDestroyNotify) datetime_location_free);
}

static void datetimeLocationsReload (DatetimeLocations *pLocations)
{
    DatetimeLocationsPrivate *pPrivate = pLocations->pPrivate;
    GPtrArray *lItems = g_ptr_array_new_with_free_func ((GDestroyNotify) datetime_location_free);
    gchar **lTimezones = NULL;

    g_object_get (pPrivate->pSettings, SETTINGS_LOCATIONS_S, &lTimezones, NULL);

    for (gchar **pTimezone = lTimezones; pTimezone != NULL && *pTimezone != NULL; pTimezone++)
    {
        gchar *sName = NULL;
        DatetimeLocation *pLocation = NULL;

        if (**pTimezone == '\0')
            continue;

        const gchar *sTimezoneName = strrchr (*pTimezone, '/');
        sName = g_strdup (sTimezoneName != NULL ? sTimezoneName + 1 : *pTimezone);

        for (gchar *pCharacter = sName; *pCharacter != '\0'; pCharacter++)
        {
            if (*pCharacter == '_')
                *pCharacter = ' ';
        }

        pLocation = datetime_location_new (*pTimezone, sName);

        if (pLocation == NULL)
            g_debug ("Ignoring invalid timezone identifier '%s' in locations setting", *pTimezone);

        else
        {
            gboolean bDuplicate = FALSE;

            for (guint nIndex = 0; nIndex < lItems->len; nIndex++)
            {
                DatetimeLocation *pExisting = g_ptr_array_index (lItems, nIndex);

                if (g_strcmp0 (pExisting->sTimezone, pLocation->sTimezone) == 0)
                {
                    bDuplicate = TRUE;

                    break;
                }
            }

            if (bDuplicate)
                datetime_location_free (pLocation);

            else
                g_ptr_array_add (lItems, pLocation);
        }

        g_free (sName);
    }

    g_strfreev (lTimezones);

    gboolean bItemsEqual = pPrivate->lItems->len == lItems->len;

    for (guint nIndex = 0; bItemsEqual && nIndex < lItems->len; nIndex++)
    {
        bItemsEqual = datetime_location_equal (g_ptr_array_index (pPrivate->lItems, nIndex),
                                               g_ptr_array_index (lItems, nIndex));
    }

    if (bItemsEqual)
    {
        g_ptr_array_unref (lItems);
        return;
    }

    g_ptr_array_unref (pPrivate->lItems);
    pPrivate->lItems = lItems;
    g_object_notify_by_pspec (G_OBJECT (pLocations), g_pProperties[PROP_ITEMS]);
}

static void datetimeLocationsSettingsChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    datetimeLocationsReload (DATETIME_LOCATIONS (pUserData));
}

DatetimeLocations* datetime_locations_new (void)
{
    return g_object_new (DATETIME_TYPE_LOCATIONS, NULL);
}

DatetimeLocations* datetime_settings_locations_new (Settings *pSettings)
{
    DatetimeLocations *pLocations = NULL;

    g_return_val_if_fail (SETTINGS_IS (pSettings), NULL);

    pLocations = datetime_locations_new ();
    pLocations->pPrivate->pSettings = g_object_ref (pSettings);

    g_signal_connect_object (pSettings,
                             "notify::" SETTINGS_LOCATIONS_S,
                             G_CALLBACK (datetimeLocationsSettingsChanged),
                             pLocations,
                             0);

    datetimeLocationsReload (pLocations);

    return pLocations;
}

GPtrArray* datetime_locations_get_items (DatetimeLocations *pLocations)
{
    g_return_val_if_fail (DATETIME_IS_LOCATIONS (pLocations), NULL);

    return g_ptr_array_ref (pLocations->pPrivate->lItems);
}
