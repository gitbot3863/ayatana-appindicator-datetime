#ifndef INDICATOR_DATETIME_SETTINGS_H
#define INDICATOR_DATETIME_SETTINGS_H

#include <gio/gio.h>

G_BEGIN_DECLS

typedef enum
{
    TIME_FORMAT_MODE_LOCALE_DEFAULT,
    TIME_FORMAT_MODE_12_HOUR,
    TIME_FORMAT_MODE_24_HOUR
}
TimeFormatMode;

GType time_format_mode_get_type (void) G_GNUC_CONST;
#define TIME_TYPE_FORMAT_MODE (time_format_mode_get_type ())

#define SETTINGS_INTERFACE              "org.ayatana.appindicator.datetime"
#define SETTINGS_TIME_FORMAT_S          "time-format"
#define SETTINGS_SHOW_SECONDS_S         "show-seconds"
#define SETTINGS_SHOW_DAY_S             "show-day"
#define SETTINGS_SHOW_DATE_S            "show-date"
#define SETTINGS_SHOW_YEAR_S            "show-year"
#define SETTINGS_CUSTOM_TIME_FORMAT_S   "custom-time-format"
#define SETTINGS_SHOW_WEEK_NUMBERS_S    "show-week-numbers"
#define SETTINGS_LOCATIONS_S            "locations"

typedef struct _Settings Settings;

typedef struct
{
    GObjectClass cParent;
}
SettingsClass;

GType settings_get_type (void) G_GNUC_CONST;
#define SETTINGS_TYPE (settings_get_type ())
#define SETTINGS(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), SETTINGS_TYPE, Settings))
#define IS_SETTINGS(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), SETTINGS_TYPE))

Settings* settings_new (void);
Settings* settings_new_live (void);
G_END_DECLS

#endif // INDICATOR_DATETIME_SETTINGS_H
