#pragma once

#include <glib.h>

G_BEGIN_DECLS

GDateTime* datetimeNew (GTimeZone *pTimezone, gint nYear, gint nMonth, gint nDay, gint nHour, gint nMinute, gdouble fSeconds);
GDateTime* datetimeNewFromUnix (GTimeZone *pTimezone, gint64 nUnixTime);
GDateTime* datetimeNewNow (GTimeZone *pTimezone);
GDateTime* datetimeToTimezone (GDateTime *pDateTime, const gchar *sIdentifier);
GDateTime* datetimeStartOfMonth (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetimeStartOfDay (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetimeStartOfMinute (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetimeEndOfDay (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetimeEndOfMonth (GDateTime *pDateTime, GTimeZone *pTimezone);
GDateTime* datetimeAddFull (GDateTime *pDateTime, gint nYears, gint nMonths, gint nDays, gint nHours, gint nMinutes, gdouble fSeconds);
gchar* datetimeFormat (GDateTime *pDateTime, const gchar *sFormat);
void datetimeGetYmd (GDateTime *pDateTime, gint *pYear, gint *pMonth, gint *pDay);
gint datetimeGetDayOfMonth (GDateTime *pDateTime);
gint datetimeGetHour (GDateTime *pDateTime);
gint datetimeGetMinute (GDateTime *pDateTime);
gdouble datetimeGetSeconds (GDateTime *pDateTime);
gint64 datetimeToUnix (GDateTime *pDateTime);
gint datetimeCompare (GDateTime *pFirst, GDateTime *pSecond);
gboolean datetimeIsSameDay (GDateTime *pFirst, GDateTime *pSecond);
gboolean datetimeIsSameMinute (GDateTime *pFirst, GDateTime *pSecond);

G_END_DECLS
