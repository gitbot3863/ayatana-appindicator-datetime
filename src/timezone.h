#ifndef INDICATOR_DATETIME_TIMEZONE_H
#define INDICATOR_DATETIME_TIMEZONE_H

#include <gio/gio.h>

G_BEGIN_DECLS

typedef struct _DatetimeTimezone DatetimeTimezone;
typedef struct _DatetimeTimedatedTimezone DatetimeTimedatedTimezone;

typedef struct
{
    GObjectClass cParent;
}
DatetimeTimezoneClass;

typedef struct
{
    DatetimeTimezoneClass cParent;
}
DatetimeTimedatedTimezoneClass;

GType datetimeTimezone_get_type (void) G_GNUC_CONST;
GType datetimeTimedatedTimezone_get_type (void) G_GNUC_CONST;

#define DATETIME_TYPE_TIMEZONE (datetimeTimezone_get_type ())
#define DATETIME_TYPE_TIMEDATED_TIMEZONE (datetimeTimedatedTimezone_get_type ())

#define DATETIME_TIMEZONE(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), DATETIME_TYPE_TIMEZONE, DatetimeTimezone))
#define DATETIME_IS_TIMEZONE(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), DATETIME_TYPE_TIMEZONE))
#define DATETIME_TIMEDATED_TIMEZONE(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), DATETIME_TYPE_TIMEDATED_TIMEZONE, DatetimeTimedatedTimezone))
#define DATETIME_IS_TIMEDATED_TIMEZONE(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), DATETIME_TYPE_TIMEDATED_TIMEZONE))

DatetimeTimezone* datetime_timezone_new (void);
DatetimeTimedatedTimezone* datetime_timedated_timezone_new (GDBusConnection *pConnection);
G_END_DECLS

#endif // INDICATOR_DATETIME_TIMEZONE_H
