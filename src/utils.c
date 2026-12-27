#include "utils.h"

#include <glib.h>
#include <glib/gi18n.h>

#include <locale.h>
#include <langinfo.h>
#include <string.h>

/* Check the system locale setting to see if the format is 24-hour
   time or 12-hour time */
gboolean is_locale_12h (void)
{
    gint nIndex;
    static const gchar *lFormats24h[] = {"%H", "%R", "%T", "%OH", "%k", NULL};
    const gchar *sTimeFormat = nl_langinfo(T_FMT);

    for (nIndex = 0; lFormats24h[nIndex] != NULL; nIndex++)
        if (strstr (sTimeFormat, lFormats24h[nIndex]) != NULL)
            return FALSE;

    return TRUE;
}

/***
****
***/

typedef enum
{
    DATE_PROXIMITY_TODAY,
    DATE_PROXIMITY_TOMORROW,
    DATE_PROXIMITY_WEEK,
    DATE_PROXIMITY_FAR
}
date_proximity_t;


const gchar* T_ (const gchar *sMessage)
{
    /* General strategy here is to make sure LANGUAGE is empty (since that
       trumps all LC_* vars) and then to temporarily swap LC_TIME and
       LC_MESSAGES.  Then have gettext translate msg.

       We strdup the strings because the setlocale & *env functions do not
       guarantee anything about the storage used for the string, and thus
       the string may not be portably safe after multiple calls.

       Note that while you might think g_dcgettext would do the trick here,
       that actually looks in /usr/share/locale/XX/LC_TIME, not the
       LC_MESSAGES directory, so we won't find any translation there.
     */

    gchar *sMessageLocale = g_strdup (setlocale (LC_MESSAGES, NULL));
    const gchar *sTimeLocale = setlocale (LC_TIME, NULL);
    gchar *sLanguage = g_strdup (g_getenv ("LANGUAGE"));

    if (sLanguage)
        g_unsetenv ("LANGUAGE");
    setlocale (LC_MESSAGES, sTimeLocale);

    /* Get the LC_TIME version */
    const gchar *sResult = _(sMessage);

    /* Put everything back the way it was */
    setlocale (LC_MESSAGES, sMessageLocale);

    if (sLanguage)
        g_setenv ("LANGUAGE", sLanguage, TRUE);

    g_free (sMessageLocale);
    g_free (sLanguage);

    return sResult;
}


/**
 * _ a time today should be shown as just the time (e.g. “3:55 PM”)
 * _ a full-day event today should be shown as “Today”
 * _ a time any other day this week should be shown as the short version of the
 *   day and time (e.g. “Wed 3:55 PM”)
 * _ a full-day event tomorrow should be shown as “Tomorrow”
 * _ a full-day event another day this week should be shown as the
 *   weekday (e.g. “Friday”)
 * _ a time after this week should be shown as the short version of the day,
 *   date, and time (e.g. “Wed 21 Apr 3:55 PM”)
 * _ a full-day event after this week should be shown as the short version of
 *   the day and date (e.g. “Wed 21 Apr”).
 * _ in addition, when presenting the times of upcoming events, the time should
 *   be followed by the timezone if it is different from the one the computer
 *   is currently set to. For example, “Wed 3:55 PM UTC−5”.
 */
gchar* generate_full_format_string_at_time (GDateTime *pNow, GDateTime *pThen, GDateTime *pThenEnd)
{
    GString *pResult = g_string_new (NULL);

    if (pThen != NULL)
    {
        gboolean bFullDay = pThenEnd && (g_date_time_difference (pThenEnd, pThen) >= G_TIME_SPAN_DAY);
        date_proximity_t eProximity = DATE_PROXIMITY_FAR;
        gint nNowYear = 0;
        gint nNowMonth = 0;
        gint nNowDay = 0;
        gint nThenYear = 0;
        gint nThenMonth = 0;
        gint nThenDay = 0;

        if (g_date_time_difference (pThen, pNow) >= -G_USEC_PER_SEC)
        {
            g_date_time_get_ymd (pNow, &nNowYear, &nNowMonth, &nNowDay);
            g_date_time_get_ymd (pThen, &nThenYear, &nThenMonth, &nThenDay);

            if (nNowYear == nThenYear && nNowMonth == nThenMonth && nNowDay == nThenDay)
                eProximity = DATE_PROXIMITY_TODAY;

            if (eProximity == DATE_PROXIMITY_FAR)
            {
                GDateTime *pTomorrow = g_date_time_add_days (pNow, 1);
                gint nTomorrowYear = 0;
                gint nTomorrowMonth = 0;
                gint nTomorrowDay = 0;

                g_date_time_get_ymd (pTomorrow, &nTomorrowYear, &nTomorrowMonth, &nTomorrowDay);

                if (nTomorrowYear == nThenYear && nTomorrowMonth == nThenMonth && nTomorrowDay == nThenDay)
                    eProximity = DATE_PROXIMITY_TOMORROW;

                g_date_time_unref (pTomorrow);
            }

            if (eProximity == DATE_PROXIMITY_FAR)
            {
                GDateTime *pWeek = g_date_time_add_days (pNow, 6);
                GDateTime *pWeekBound = g_date_time_new_local (g_date_time_get_year (pWeek),
                                                                g_date_time_get_month (pWeek),
                                                                g_date_time_get_day_of_month (pWeek),
                                                                23, 59, 59.9);

                if (g_date_time_compare (pThen, pWeekBound) <= 0)
                    eProximity = DATE_PROXIMITY_WEEK;

                g_date_time_unref (pWeekBound);
                g_date_time_unref (pWeek);
            }
        }

        if (bFullDay)
        {
            switch (eProximity)
            {
                case DATE_PROXIMITY_TODAY:
                    g_string_assign (pResult, T_("Today"));

                    break;

                case DATE_PROXIMITY_TOMORROW:
                    g_string_assign (pResult, T_("Tomorrow"));

                    break;

                case DATE_PROXIMITY_WEEK:
                    /* This is a strftime(3) format string indicating the unabbreviated weekday. */
                    g_string_assign (pResult, T_("%A"));

                    break;

                case DATE_PROXIMITY_FAR:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing full-day events that are over a week away.
                       en_US example: "%a %b %d" --> "Sat Oct 31"
                       en_GB example: "%a %d %b" --> "Sat 31 Oct"
                       zh_CN example(?): "%m月%d日 周%a" --> "10月31日 周六" */
                    g_string_assign (pResult, T_("%a %d %b"));

                    break;
            }
        }
        else if (is_locale_12h ())
        {
            switch (eProximity)
            {
                case DATE_PROXIMITY_TODAY:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 12-hour clock, events/appointments that happen today.
                       en_US example: "%l:%M %p" --> "1:00 PM" */
                    g_string_assign (pResult, T_("%l:%M %p"));

                    break;

                case DATE_PROXIMITY_TOMORROW:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 12-hour clock, events/appointments that happen tomorrow.
                       (Note: the space between the day and the time is an em space (unicode character 2003), which is
                       slightly wider than a normal space.)
                       en_US example: "Tomorrow %l:%M %p" --> "Tomorrow 1:00 PM" */
                    g_string_assign (pResult, T_("Tomorrow %l:%M %p"));

                    break;

                case DATE_PROXIMITY_WEEK:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 12-hour clock, events/appointments that happen this week.
                       (Note: the space between the day and the time is an em space (unicode character 2003), which is
                       slightly wider than a normal space.)
                       en_US example: "Tomorrow %l:%M %p" --> "Fri 1:00 PM" */
                    g_string_assign (pResult, T_("%a %l:%M %p"));

                    break;

                case DATE_PROXIMITY_FAR:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 12-hour clock, events/appointments that happen over a week from now.
                       (Note: the space between the day and the time is an em space (unicode character 2003), which is
                       slightly wider than a normal space.)
                       en_US example: "%a %b %d %l:%M %p" --> "Fri Oct 31 1:00 PM"
                       en_GB example: "%a %d %b %l:%M %p" --> "Fri 31 Oct 1:00 PM" */
                    g_string_assign (pResult, T_("%a %d %b %l:%M %p"));

                    break;
            }
        }
        else
        {
            switch (eProximity)
            {
                case DATE_PROXIMITY_TODAY:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 24-hour clock, events/appointments that happen today.
                       en_US example: "%H:%M" --> "13:00" */
                    g_string_assign (pResult, T_("%H:%M"));

                    break;

                case DATE_PROXIMITY_TOMORROW:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 24-hour clock, events/appointments that happen tomorrow.
                       (Note: the space between the day and the time is an em space (unicode character 2003), which is
                       slightly wider than a normal space.)
                       en_US example: "Tomorrow %l:%M %p" --> "Tomorrow 13:00" */
                    g_string_assign (pResult, T_("Tomorrow %H:%M"));

                    break;

                case DATE_PROXIMITY_WEEK:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 24-hour clock, events/appointments that happen this week.
                       (Note: the space between the day and the time is an em space (unicode character 2003), which is
                       slightly wider than a normal space.)
                       en_US example: "%a %H:%M" --> "Fri 13:00" */
                    g_string_assign (pResult, T_("%a %H:%M"));

                    break;

                case DATE_PROXIMITY_FAR:
                    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
                       This format string is used for showing, on a 24-hour clock, events/appointments that happen over a week from now.
                       (Note: the space between the day and the time is an em space (unicode character 2003), which is
                       slightly wider than a normal space.)
                       en_US example: "%a %b %d %H:%M" --> "Fri Oct 31 13:00"
                       en_GB example: "%a %d %b %H:%M" --> "Fri 31 Oct 13:00" */
                    g_string_assign (pResult, T_("%a %d %b %H:%M"));

                    break;
            }
        }

        /* if it's an appointment in a different timezone (and doesn't run for a full day)
           then the time should be followed by its timezone. */

        if ((pThenEnd != NULL) &&
            (!bFullDay) &&
            ((g_date_time_get_utc_offset (pNow) != g_date_time_get_utc_offset (pThen))))
        {
            g_string_append_printf (pResult, " %s", g_date_time_get_timezone_abbreviation (pThen));
        }
    }

    return g_string_free (pResult, FALSE);
}
