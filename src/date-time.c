#include "date-time.h"

GDateTime* datetime_new (GTimeZone *pTimezone, gint nYear, gint nMonth, gint nDay, gint nHour, gint nMinute, gdouble fSeconds)
{
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pDateTime = g_date_time_new (pTimezone, nYear, nMonth, nDay, nHour, nMinute, fSeconds);

    return pDateTime;
}

GDateTime* datetime_new_from_unix (GTimeZone *pTimezone, gint64 nUnixTime)
{
    GDateTime *pUtcDateTime = NULL;
    GDateTime *pDateTime = NULL;

    g_return_val_if_fail (pTimezone != NULL, NULL);

    pUtcDateTime = g_date_time_new_from_unix_utc (nUnixTime);

    if (pUtcDateTime != NULL)
    {
        pDateTime = g_date_time_to_timezone (pUtcDateTime, pTimezone);
        g_date_time_unref (pUtcDateTime);
    }

    return pDateTime;
}

GDateTime* datetime_new_now (GTimeZone *pTimezone)
{
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pDateTime = g_date_time_new_now (pTimezone);

    return pDateTime;
}

GDateTime* datetime_new_from_unix_local (gint64 nUnixTime)
{
    GDateTime *pDateTime = g_date_time_new_from_unix_local (nUnixTime);

    return pDateTime;
}

GDateTime* datetime_to_timezone (GDateTime *pDateTime, const gchar *sIdentifier)
{
    GTimeZone *pTimezone = NULL;
    GDateTime *pResult = NULL;

    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (sIdentifier != NULL, NULL);

    pTimezone = g_time_zone_new_identifier (sIdentifier);

    if (pTimezone == NULL)
        pTimezone = g_time_zone_new_utc ();

    pResult = g_date_time_to_timezone (pDateTime, pTimezone);
    g_time_zone_unref (pTimezone);

    return pResult;
}

GDateTime* datetime_start_of_month (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    gint nYear = 0;
    gint nMonth = 0;

    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    g_date_time_get_ymd (pDateTime, &nYear, &nMonth, NULL);

    GDateTime *pResult = datetime_new (pTimezone, nYear, nMonth, 1, 0, 0, 0);

    return pResult;
}

GDateTime* datetime_start_of_day (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    gint nYear = 0;
    gint nMonth = 0;
    gint nDay = 0;

    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    g_date_time_get_ymd (pDateTime, &nYear, &nMonth, &nDay);

    GDateTime *pResult = datetime_new (pTimezone, nYear, nMonth, nDay, 0, 0, 0);

    return pResult;
}

GDateTime* datetime_start_of_minute (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    GDateTime *pResult = datetime_new (pTimezone,
                                       g_date_time_get_year (pDateTime),
                                       g_date_time_get_month (pDateTime),
                                       g_date_time_get_day_of_month (pDateTime),
                                       g_date_time_get_hour (pDateTime),
                                       g_date_time_get_minute (pDateTime),
                                       0);

    return pResult;
}

GDateTime* datetime_end_of_day (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    GDateTime *pNextDay = NULL;
    GDateTime *pStartOfDay = NULL;
    GDateTime *pEndOfDay = NULL;

    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    pNextDay = datetime_add_days (pDateTime, 1);

    if (pNextDay != NULL)
        pStartOfDay = datetime_start_of_day (pNextDay, pTimezone);

    if (pStartOfDay != NULL)
        pEndOfDay = datetime_add_full (pStartOfDay, 0, 0, 0, 0, 0, -1);

    g_clear_pointer (&pStartOfDay, g_date_time_unref);
    g_clear_pointer (&pNextDay, g_date_time_unref);

    return pEndOfDay;
}

GDateTime* datetime_end_of_month (GDateTime *pDateTime, GTimeZone *pTimezone)
{
    GDateTime *pNextMonth = NULL;
    GDateTime *pStartOfMonth = NULL;
    GDateTime *pEndOfMonth = NULL;

    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (pTimezone != NULL, NULL);

    pNextMonth = datetime_add_full (pDateTime, 0, 1, 0, 0, 0, 0);

    if (pNextMonth != NULL)
        pStartOfMonth = datetime_start_of_month (pNextMonth, pTimezone);

    if (pStartOfMonth != NULL)
        pEndOfMonth = datetime_add_full (pStartOfMonth, 0, 0, 0, 0, 0, -1);

    g_clear_pointer (&pStartOfMonth, g_date_time_unref);
    g_clear_pointer (&pNextMonth, g_date_time_unref);

    return pEndOfMonth;
}

GDateTime* datetime_add_days (GDateTime *pDateTime, gint nDays)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);

    GDateTime *pResult = g_date_time_add_days (pDateTime, nDays);

    return pResult;
}

GDateTime* datetime_add_full (GDateTime *pDateTime, gint nYears, gint nMonths, gint nDays, gint nHours, gint nMinutes, gdouble fSeconds)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);

    GDateTime *pResult = g_date_time_add_full (pDateTime, nYears, nMonths, nDays, nHours, nMinutes, fSeconds);

    return pResult;
}

gchar* datetime_format (GDateTime *pDateTime, const gchar *sFormat)
{
    g_return_val_if_fail (pDateTime != NULL, NULL);
    g_return_val_if_fail (sFormat != NULL, NULL);

    gchar *sFormatted = g_date_time_format (pDateTime, sFormat);

    return sFormatted;
}

void datetime_get_ymd (GDateTime *pDateTime, gint *pYear, gint *pMonth, gint *pDay)
{
    g_return_if_fail (pDateTime != NULL);

    g_date_time_get_ymd (pDateTime, pYear, pMonth, pDay);
}

gint datetime_get_day_of_month (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint nDay = g_date_time_get_day_of_month (pDateTime);

    return nDay;
}

gint datetime_get_hour (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint nHour = g_date_time_get_hour (pDateTime);

    return nHour;
}

gint datetime_get_minute (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint nMinute = g_date_time_get_minute (pDateTime);

    return nMinute;
}

gdouble datetime_get_seconds (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gdouble fSeconds = g_date_time_get_seconds (pDateTime);

    return fSeconds;
}

gint64 datetime_to_unix (GDateTime *pDateTime)
{
    g_return_val_if_fail (pDateTime != NULL, 0);

    gint64 nUnixTime = g_date_time_to_unix (pDateTime);

    return nUnixTime;
}

gint datetime_compare (GDateTime *pFirst, GDateTime *pSecond)
{
    g_return_val_if_fail (pFirst != NULL, 0);
    g_return_val_if_fail (pSecond != NULL, 0);

    gint nComparison = g_date_time_compare (pFirst, pSecond);

    return nComparison;
}

gboolean datetime_is_same_day (GDateTime *pFirst, GDateTime *pSecond)
{
    if (pFirst == NULL || pSecond == NULL)
        return FALSE;

    gboolean bSameDay = g_date_time_get_year (pFirst) == g_date_time_get_year (pSecond)
        && g_date_time_get_month (pFirst) == g_date_time_get_month (pSecond)
        && g_date_time_get_day_of_month (pFirst) == g_date_time_get_day_of_month (pSecond);

    return bSameDay;
}

gboolean datetime_is_same_minute (GDateTime *pFirst, GDateTime *pSecond)
{
    gboolean bSameDay = datetime_is_same_day (pFirst, pSecond);

    if (!bSameDay)
        return FALSE;

    gboolean bSameMinute = g_date_time_get_hour (pFirst) == g_date_time_get_hour (pSecond)
        && g_date_time_get_minute (pFirst) == g_date_time_get_minute (pSecond);

    return bSameMinute;
}
