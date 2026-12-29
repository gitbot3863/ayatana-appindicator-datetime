#include "date-time.h"

static GDateTime* datetimeAddDays (GDateTime *pDateTime, gint nDays)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);

    GDateTime *pResult = g_date_time_add_days (pDateTime, nDays);

    return pResult;
}

GDateTime* datetimeNew (GTimeZone *pTimezone, gint nYear, gint nMonth, gint nDay, gint nHour, gint nMinute, gdouble fSeconds)
{
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pDateTime = g_date_time_new (pTimezone, nYear, nMonth, nDay, nHour, nMinute, fSeconds);

    return pDateTime;
}

GDateTime* datetimeNewFromUnix (GTimeZone *pTimezone, gint64 nUnixTime)
{
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pDateTime = NULL;
    GDateTime *pUtcDateTime = g_date_time_new_from_unix_utc (nUnixTime);

    if (pUtcDateTime != NULL)
    {
        pDateTime = g_date_time_to_timezone (pUtcDateTime, pTimezone);
        g_date_time_unref (pUtcDateTime);
    }

    return pDateTime;
}

GDateTime* datetimeNewNow (GTimeZone *pTimezone)
{
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pDateTime = g_date_time_new_now (pTimezone);

    return pDateTime;
}

GDateTime* datetimeToTimezone (GDateTime *pDateTime, const gchar *sIdentifier)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (sIdentifier != NULL, NULL);

    GTimeZone *pTimezone = g_time_zone_new_identifier (sIdentifier);

    if (pTimezone == NULL)
    {
        pTimezone = g_time_zone_new_utc ();
    }

    GDateTime *pResult = g_date_time_to_timezone (pDateTime, pTimezone);
    g_time_zone_unref (pTimezone);

    return pResult;
}

GDateTime* datetimeStartOfMonth (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    gint nYear = 0;
    gint nMonth = 0;
    g_date_time_get_ymd (pDateTime, &nYear, &nMonth, NULL);

    GDateTime *pResult = datetimeNew (pTimezone, nYear, nMonth, 1, 0, 0, 0);

    return pResult;
}

GDateTime* datetimeStartOfDay (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    gint nYear = 0;
    gint nMonth = 0;
    gint nDay = 0;
    g_date_time_get_ymd (pDateTime, &nYear, &nMonth, &nDay);

    GDateTime *pResult = datetimeNew (pTimezone, nYear, nMonth, nDay, 0, 0, 0);

    return pResult;
}

GDateTime* datetimeStartOfMinute (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    gint nYear = g_date_time_get_year (pDateTime);
    gint nMonth = g_date_time_get_month (pDateTime);
    gint nDay = g_date_time_get_day_of_month (pDateTime);
    gint nHour = g_date_time_get_hour (pDateTime);
    gint nMinute = g_date_time_get_minute (pDateTime);
    GDateTime *pResult = datetimeNew (pTimezone, nYear, nMonth, nDay, nHour, nMinute, 0);

    return pResult;
}

GDateTime* datetimeEndOfDay (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pNextDay = datetimeAddDays (pDateTime, 1);
    GDateTime *pStartOfDay = NULL;
    GDateTime *pEndOfDay = NULL;

    if (pNextDay != NULL)
    {
        pStartOfDay = datetimeStartOfDay (pNextDay, pTimezone);
    }

    if (pStartOfDay != NULL)
    {
        pEndOfDay = datetimeAddFull (pStartOfDay, 0, 0, 0, 0, 0, -1);
    }

    g_clear_pointer (&pStartOfDay, g_date_time_unref);
    g_clear_pointer (&pNextDay, g_date_time_unref);

    return pEndOfDay;
}

GDateTime* datetimeEndOfMonth (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pNextMonth = datetimeAddFull (pDateTime, 0, 1, 0, 0, 0, 0);
    GDateTime *pStartOfMonth = NULL;
    GDateTime *pEndOfMonth = NULL;

    if (pNextMonth != NULL)
    {
        pStartOfMonth = datetimeStartOfMonth (pNextMonth, pTimezone);
    }

    if (pStartOfMonth != NULL)
    {
        pEndOfMonth = datetimeAddFull (pStartOfMonth, 0, 0, 0, 0, 0, -1);
    }

    g_clear_pointer (&pStartOfMonth, g_date_time_unref);
    g_clear_pointer (&pNextMonth, g_date_time_unref);

    return pEndOfMonth;
}

GDateTime* datetimeAddFull (GDateTime *pDateTime, gint nYears, gint nMonths, gint nDays, gint nHours, gint nMinutes, gdouble fSeconds)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);

    GDateTime *pResult = g_date_time_add_full (pDateTime, nYears, nMonths, nDays, nHours, nMinutes, fSeconds);

    return pResult;
}

gchar* datetimeFormat (GDateTime *pDateTime, const gchar *sFormat)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (sFormat != NULL, NULL);

    gchar *sFormatted = g_date_time_format (pDateTime, sFormat);

    return sFormatted;
}

void datetimeGetYmd (GDateTime *pDateTime, gint *pYear, gint *pMonth, gint *pDay)
{
    g_return_if_fail (pDateTime != NULL);

    g_date_time_get_ymd (pDateTime, pYear, pMonth, pDay);
}

gint datetimeGetDayOfMonth (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint nDay = g_date_time_get_day_of_month (pDateTime);

    return nDay;
}

gint datetimeGetHour (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint nHour = g_date_time_get_hour (pDateTime);

    return nHour;
}

gint datetimeGetMinute (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint nMinute = g_date_time_get_minute (pDateTime);

    return nMinute;
}

gdouble datetimeGetSeconds (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gdouble fSeconds = g_date_time_get_seconds (pDateTime);

    return fSeconds;
}

gint64 datetimeToUnix (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint64 nUnixTime = g_date_time_to_unix (pDateTime);

    return nUnixTime;
}

gint datetimeCompare (GDateTime *pFirst, GDateTime *pSecond)
{
    g_return_val_if_fail (pFirst != NULL, 0);
    g_return_val_if_fail (pSecond != NULL, 0);

    gint nComparison = g_date_time_compare (pFirst, pSecond);

    return nComparison;
}

gboolean datetimeIsSameDay (GDateTime *pFirst, GDateTime *pSecond)
{
    if (pFirst == NULL || pSecond == NULL)
    {
        return FALSE;
    }

    gint nYearFirst = g_date_time_get_year (pFirst);
    gint nMonthFirst = g_date_time_get_month (pFirst);
    gint nDayFirst = g_date_time_get_day_of_month (pFirst);
    gint nYearSecond = g_date_time_get_year (pSecond);
    gint nMonthSecond = g_date_time_get_month (pSecond);
    gint nDaySecond = g_date_time_get_day_of_month (pSecond);

    gboolean bSameDay = nYearFirst == nYearSecond && nMonthFirst == nMonthSecond && nDayFirst == nDaySecond;

    return bSameDay;
}

gboolean datetimeIsSameMinute (GDateTime *pFirst, GDateTime *pSecond)
{
    gboolean bSameDay = datetimeIsSameDay (pFirst, pSecond);

    if (!bSameDay)
    {
        return FALSE;
    }

    gint nHourFirst = g_date_time_get_hour (pFirst);
    gint nMinuteFirst = g_date_time_get_minute (pFirst);
    gint nHourSecond = g_date_time_get_hour (pSecond);
    gint nMinuteSecond = g_date_time_get_minute (pSecond);
    gboolean bSameMinute = nHourFirst == nHourSecond && nMinuteFirst == nMinuteSecond;

    return bSameMinute;
}
