#include <string.h>
#include "locations.h"

G_DEFINE_TYPE (Locations, locations, G_TYPE_OBJECT)

enum
{
    PROP_0,
    PROP_ITEMS,
    N_PROPERTIES
};

static GParamSpec *m_lProperties[N_PROPERTIES];

Location* locationNew (const gchar *sTimezone, const gchar *sName)
{
    g_return_val_if_fail (sTimezone != NULL && *sTimezone != '\0', NULL);

    GTimeZone *pTimezone = g_time_zone_new_identifier (sTimezone);

    if (pTimezone == NULL)
    {
        return NULL;
    }

    GDateTime *pNow = g_date_time_new_now (pTimezone);

    if (pNow == NULL)
    {
        g_time_zone_unref (pTimezone);

        return NULL;
    }

    Location *pLocation = g_new0 (Location, 1);
    pLocation->sTimezone = g_strdup (sTimezone);
    pLocation->sName = g_strdup (sName != NULL && *sName != '\0' ? sName : sTimezone);
    pLocation->nOffset = g_date_time_get_utc_offset (pNow);

    g_date_time_unref (pNow);
    g_time_zone_unref (pTimezone);

    return pLocation;
}

Location* locationCopy (const Location *pLocation)
{
    g_return_val_if_fail (pLocation != NULL, NULL);

    Location *pCopy = g_new0 (Location, 1);
    pCopy->sTimezone = g_strdup (pLocation->sTimezone);
    pCopy->sName = g_strdup (pLocation->sName);
    pCopy->nOffset = pLocation->nOffset;

    return pCopy;
}

void locationFree (Location *pLocation)
{
    if (pLocation == NULL)
    {
        return;
    }

    g_free (pLocation->sTimezone);
    g_free (pLocation->sName);
    g_free (pLocation);
}

gboolean locationEqual (const Location *pFirst, const Location *pSecond)
{
    if (pFirst == pSecond)
    {
        return TRUE;
    }

    if (pFirst == NULL || pSecond == NULL)
    {
        return FALSE;
    }

    gint nTimezoneComp = g_strcmp0 (pFirst->sTimezone, pSecond->sTimezone);
    gint nNameComp = g_strcmp0 (pFirst->sName, pSecond->sName);

    return nTimezoneComp == 0 && nNameComp == 0 && pFirst->nOffset == pSecond->nOffset;
}

const gchar* locationGetTimezone (const Location *pLocation)
{
    g_return_val_if_fail (pLocation != NULL, NULL);

    return pLocation->sTimezone;
}

const gchar* locationGetName (const Location *pLocation)
{
    g_return_val_if_fail (pLocation != NULL, NULL);

    return pLocation->sName;
}

gint64 locationGetOffset (const Location *pLocation)
{
    g_return_val_if_fail (pLocation != NULL, 0);

    return pLocation->nOffset;
}

static void getProperty (GObject *pObject, guint nPropertyId, GValue *pValue, GParamSpec *pParamSpec)
{
    Locations *self = LOCATIONS (pObject);

    switch (nPropertyId)
    {
        case PROP_ITEMS:
        {
            g_value_set_boxed (pValue, self->pPrivate->lItems);

            break;
        }
        default:
        {
            G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

            break;
        }
    }
}

static void finalize (GObject *pObject)
{
    Locations *self = LOCATIONS (pObject);

    g_clear_pointer (&self->pPrivate->lItems, g_ptr_array_unref);
    g_clear_object (&self->pPrivate->pSettings);
    g_clear_pointer (&self->pPrivate, g_free);

    G_OBJECT_CLASS (locations_parent_class)->finalize (pObject);
}

static void locations_init (Locations *self)
{
    self->pPrivate = g_new0 (LocationsPrivate, 1);
    self->pPrivate->lItems = g_ptr_array_new_with_free_func ((GDestroyNotify) locationFree);
}

static void locations_class_init (LocationsClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->get_property = getProperty;
    pObjectClass->finalize = finalize;

    m_lProperties[PROP_ITEMS] = g_param_spec_boxed ("items", "Locations", "The ordered locations to display", G_TYPE_PTR_ARRAY, G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (pObjectClass, N_PROPERTIES, m_lProperties);
}

static void reload (Locations *self)
{
    GPtrArray *lItems = g_ptr_array_new_with_free_func ((GDestroyNotify) locationFree);
    gchar **lTimezones = NULL;
    g_object_get (self->pPrivate->pSettings, SETTINGS_LOCATIONS_S, &lTimezones, NULL);

    for (gchar **pTimezone = lTimezones; pTimezone != NULL && *pTimezone != NULL; pTimezone++)
    {
        if (**pTimezone == '\0')
        {
            continue;
        }

        const gchar *sTimezoneName = strrchr (*pTimezone, '/');
        gchar *sName = g_strdup (sTimezoneName != NULL ? sTimezoneName + 1 : *pTimezone);

        for (gchar *pCharacter = sName; *pCharacter != '\0'; pCharacter++)
        {
            if (*pCharacter == '_')
            {
                *pCharacter = ' ';
            }
        }

        Location *pLocation = locationNew (*pTimezone, sName);

        if (pLocation == NULL)
        {
            g_debug ("Ignoring invalid timezone identifier '%s' in locations setting", *pTimezone);
        }
        else
        {
            gboolean bDuplicate = FALSE;

            for (guint nIndex = 0; nIndex < lItems->len; nIndex++)
            {
                Location *pExisting = g_ptr_array_index (lItems, nIndex);

                if (g_strcmp0 (pExisting->sTimezone, pLocation->sTimezone) == 0)
                {
                    bDuplicate = TRUE;

                    break;
                }
            }

            if (bDuplicate)
            {
                locationFree (pLocation);
            }
            else
            {
                g_ptr_array_add (lItems, pLocation);
            }
        }

        g_free (sName);
    }

    g_strfreev (lTimezones);

    gboolean bItemsEqual = self->pPrivate->lItems->len == lItems->len;

    for (guint nIndex = 0; bItemsEqual && nIndex < lItems->len; nIndex++)
    {
        Location *pLocationThis = g_ptr_array_index (lItems, nIndex);
        Location *pLocationPrivate = g_ptr_array_index (self->pPrivate->lItems, nIndex);
        bItemsEqual = locationEqual (pLocationPrivate, pLocationThis);
    }

    if (bItemsEqual)
    {
        g_ptr_array_unref (lItems);

        return;
    }

    g_ptr_array_unref (self->pPrivate->lItems);
    self->pPrivate->lItems = lItems;
    g_object_notify_by_pspec (G_OBJECT (self), m_lProperties[PROP_ITEMS]);
}

static void onSettingsChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    reload (LOCATIONS (pUserData));
}

Locations* locations_new (void)
{
    Locations *self = g_object_new (LOCATIONS_TYPE, NULL);

    return self;
}

Locations* locationsSettingsNew (Settings *pSettings)
{
    g_return_val_if_fail (IS_SETTINGS (pSettings), NULL);

    Locations *self = locations_new ();
    self->pPrivate->pSettings = g_object_ref (pSettings);

    g_signal_connect_object (pSettings, "notify::" SETTINGS_LOCATIONS_S, G_CALLBACK (onSettingsChanged), self, 0);

    reload (self);

    return self;
}

GPtrArray* locationsGetItems (Locations *self)
{
    g_return_val_if_fail (IS_LOCATIONS (self), NULL);

    GPtrArray *lItems = g_ptr_array_ref (self->pPrivate->lItems);

    return lItems;
}
