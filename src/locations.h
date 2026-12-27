#ifndef INDICATOR_DATETIME_LOCATIONS_H
#define INDICATOR_DATETIME_LOCATIONS_H

#include "settings.h"

G_BEGIN_DECLS

typedef struct _DatetimeLocation DatetimeLocation;
typedef struct _DatetimeLocations DatetimeLocations;

typedef struct
{
    GObjectClass cParent;
}
DatetimeLocationsClass;

GType datetimeLocations_get_type (void) G_GNUC_CONST;
#define DATETIME_TYPE_LOCATIONS (datetimeLocations_get_type ())
#define DATETIME_LOCATIONS(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), DATETIME_TYPE_LOCATIONS, DatetimeLocations))
#define DATETIME_IS_LOCATIONS(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), DATETIME_TYPE_LOCATIONS))

DatetimeLocation* datetime_location_new (const gchar *sTimezone, const gchar *sName);
DatetimeLocation* datetime_location_copy (const DatetimeLocation *pLocation);
void datetime_location_free (DatetimeLocation *pLocation);
gboolean datetime_location_equal (const DatetimeLocation *pFirst, const DatetimeLocation *pSecond);
const gchar* datetime_location_get_timezone (const DatetimeLocation *pLocation);
const gchar* datetime_location_get_name (const DatetimeLocation *pLocation);
gint64 datetime_location_get_offset (const DatetimeLocation *pLocation);
DatetimeLocations* datetime_locations_new (void);
DatetimeLocations* datetime_settings_locations_new (Settings *pSettings);
GPtrArray* datetime_locations_get_items (DatetimeLocations *pLocations);
G_END_DECLS

#endif // INDICATOR_DATETIME_LOCATIONS_H
