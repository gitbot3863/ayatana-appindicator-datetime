#ifndef INDICATOR_DATETIME_DATE_TIME_H
#define INDICATOR_DATETIME_DATE_TIME_H

#include <glib.h>

G_BEGIN_DECLS

/* Returned GDateTime values are owned by the caller; release them with g_date_time_unref(). */
GDateTime* datetime_new (GTimeZone *pTimezone, gint nYear, gint nMonth, gint nDay, gint nHour, gint nMinute, gdouble fSeconds);
GDateTime* datetime_new_from_unix (GTimeZone *pTimezone, gint64 nUnixTime);
GDateTime* datetime_new_now (GTimeZone *pTimezone);
GDateTime* datetime_new_from_unix_local (gint64 nUnixTime);
GDateTime* datetime_to_timezone (GDateTime *pDateTime, const gchar *sIdentifier);
GDateTime* datetime_start_of_month (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetime_start_of_day (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetime_start_of_minute (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetime_end_of_day (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetime_end_of_month (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetime_add_days (GDateTime *pDateTime, gint nDays);
GDateTime* datetime_add_full (GDateTime *pDateTime, gint nYears, gint nMonths, gint nDays, gint nHours, gint nMinutes, gdouble fSeconds);
gchar* datetime_format (GDateTime *pDateTime, const gchar *sFormat);
void datetime_get_ymd (GDateTime *pDateTime, gint *pYear, gint *pMonth, gint *pDay);
gint datetime_get_day_of_month (GDateTime *pDateTime);
gint datetime_get_hour (GDateTime *pDateTime);
gint datetime_get_minute (GDateTime *pDateTime);
gdouble datetime_get_seconds (GDateTime *pDateTime);
gint64 datetime_to_unix (GDateTime *pDateTime);
gint datetime_compare (GDateTime *pFirst, GDateTime *pSecond);
gboolean datetime_is_same_day (GDateTime *pFirst, GDateTime *pSecond);
gboolean datetime_is_same_minute (GDateTime *pFirst, GDateTime *pSecond);
G_END_DECLS

#endif // INDICATOR_DATETIME_DATE_TIME_H
