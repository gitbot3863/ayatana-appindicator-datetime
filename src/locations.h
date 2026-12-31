#pragma once

#include "settings.h"

G_BEGIN_DECLS

#define LOCATIONS_TYPE (locations_get_type ())
#define LOCATIONS(pObject) (G_TYPE_CHECK_INSTANCE_CAST ((pObject), LOCATIONS_TYPE, Locations))
#define IS_LOCATIONS(pObject) (G_TYPE_CHECK_INSTANCE_TYPE ((pObject), LOCATIONS_TYPE))

typedef struct
{
    gchar *sTimezone;
    gchar *sName;
    gint64 nOffset;
} Location;

typedef struct
{
    GPtrArray *lItems;
    Settings *pSettings;
}
LocationsPrivate;

typedef struct
{
    GObject cParent;
    LocationsPrivate *pPrivate;
} Locations;

typedef struct
{
    GObjectClass cParent;
}
LocationsClass;

GType locations_get_type (void) G_GNUC_CONST;
Location* locationNew (const gchar *sTimezone, const gchar *sName);
Location* locationCopy (const Location *pLocation);
void locationFree (Location *pLocation);
gboolean locationEqual (const Location *pFirst, const Location *pSecond);
const gchar* locationGetTimezone (const Location *pLocation);
const gchar* locationGetName (const Location *pLocation);
gint64 locationGetOffset (const Location *pLocation);
Locations* locations_new (void);
Locations* locationsSettingsNew (Settings *pSettings);
GPtrArray* locationsGetItems (Locations *pLocations);

G_END_DECLS
