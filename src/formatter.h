#ifndef INDICATOR_DATETIME_FORMATTER_H
#define INDICATOR_DATETIME_FORMATTER_H

#include "clock.h"
#include "settings.h"

#include <gio/gio.h>

G_BEGIN_DECLS

typedef struct _DatetimeFormatter DatetimeFormatter;
typedef struct
{
    GObjectClass cParent;
}
DatetimeFormatterClass;

/* The callback returns an owned GDateTime reference. */
typedef GDateTime *(*DatetimeFormatterGetNowFunc) (gpointer pUserData);

GType datetimeFormatter_get_type (void) G_GNUC_CONST;
#define DATETIME_TYPE_FORMATTER (datetimeFormatter_get_type ())
#define DATETIME_FORMATTER(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), DATETIME_TYPE_FORMATTER, DatetimeFormatter))
#define DATETIME_IS_FORMATTER(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), DATETIME_TYPE_FORMATTER))

/* The formatter owns references to clock and settings. */
DatetimeFormatter* datetime_formatter_new (Clock *pClock, Settings *pSettings);
/* Callback-based construction is useful for clocks supplied by test harnesses
   or other implementations. The user_data must outlive the formatter. */
DatetimeFormatter* datetime_formatter_new_with_callback (Settings *pSettings, DatetimeFormatterGetNowFunc pGetNow, gpointer pUserData);
/* Rebuild the header after an externally supplied clock changes. */
void datetime_formatter_update (DatetimeFormatter *pFormatter);
/* Returns a newly allocated string. */
gchar* datetime_formatter_get_relative_format (DatetimeFormatter *pFormatter, GDateTime *pThenBegin, GDateTime *pThenEnd);
G_END_DECLS

#endif // INDICATOR_DATETIME_FORMATTER_H
