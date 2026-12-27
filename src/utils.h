#ifndef INDICATOR_DATETIME_UTILS_H
#define INDICATOR_DATETIME_UTILS_H

#include <glib.h>

G_BEGIN_DECLS

/** \brief Returns true if the current locale prefers 12h display instead of 24h */
gboolean is_locale_12h (void);
gchar* generate_full_format_string_at_time (GDateTime *pNow, GDateTime *pThen, GDateTime *pThenEnd);
/** \brief Translate the string based on LC_TIME instead of LC_MESSAGES.
           The intent of this is to let users set LC_TIME to override
           their other locale settings when generating time format string */
const gchar* T_ (const gchar *sMessage);

G_END_DECLS

#endif // INDICATOR_DATETIME_UTILS_H
