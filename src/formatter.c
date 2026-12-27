#include "formatter.h"
#include "utils.h"

#include <glib/gi18n.h>
#include <string.h>

typedef struct
{
    Settings *pSettings;
    Clock *pClock;
    gulong nClockMinuteChangedId;
    gulong nSettingsNotifyIds[6];
    DatetimeFormatterGetNowFunc pGetNow;
    gpointer pUserData;
    gchar *sHeaderFormat;
    gchar *sHeader;
    guint nHeaderTimerId;
    guint nRelativeTimerId;
}
DatetimeFormatterPrivate;

struct _DatetimeFormatter
{
    GObject cParent;
    DatetimeFormatterPrivate *pPrivate;
};

enum
{
    PROP_0,
    PROP_HEADER_FORMAT,
    PROP_HEADER,
    N_PROPERTIES
};

static GParamSpec *g_pProperties[N_PROPERTIES];

enum
{
    SIGNAL_RELATIVE_FORMAT_CHANGED,
    N_SIGNALS
};

static guint g_nSignals[N_SIGNALS];

G_DEFINE_TYPE_WITH_PRIVATE (DatetimeFormatter, datetimeFormatter, G_TYPE_OBJECT)

static GDateTime* formatterGetNowFromClock (gpointer pUserData)
{
    Clock *pClock = CLOCK (pUserData);

    return clockGetLocaltime (pClock);
}

static void formatterClearTimer (guint *pTimerId)
{
    if (*pTimerId != 0)
    {
        g_source_remove (*pTimerId);
        *pTimerId = 0;
    }
}

/*
 * Relative date labels can change when either the local date or the date in a
 * displayed timezone changes. Quarter-hour boundaries cover timezones whose
 * UTC offsets are not whole hours (for example Newfoundland and Nepal).
 */
static const gchar* formatterGetDefaultHeaderTimeFormat (gboolean bTwelveHour, gboolean bShowSeconds)
{
    if (bTwelveHour && bShowSeconds)
        /* TRANSLATORS: a strftime(3) format for 12hr time w/seconds */
        return T_ ("%l:%M:%S %p");

    if (bTwelveHour)
        /* TRANSLATORS: a strftime(3) format for 12hr time */
        return T_ ("%l:%M %p");

    if (bShowSeconds)
        /* TRANSLATORS: a strftime(3) format for 24hr time w/seconds */
        return T_ ("%H:%M:%S");

    /* TRANSLATORS: a strftime(3) format for 24hr time */
    return T_ ("%H:%M");
}

static const gchar* formatterGetDateFormat (gboolean bShowDay, gboolean bShowDate, gboolean bShowYear)
{
    if (bShowDay && bShowDate && bShowYear)
        /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
           That will fix bug #1001595 for your locale and make the date/time in the upper-right corner of your screen look beautiful :)
           This format string shows the abbreviated weekday, day, abbreviated month, and year.
           en_US example: "%a, %b %e %Y" --> "Sat, Oct 31 2020"
           en_GB example: "%a, %e %b %Y" --> "Sat, 31 Oct 2020"
           zh_CN example(?): "%Y年%m月%d日 周%a" --> "2020年10月31日 周六" */

        return T_ ("%a, %b %e %Y");

    if (bShowDay && bShowDate)
        /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
           That will fix bug #1001595 for your locale and make the date/time in the upper-right corner of your screen look beautiful :)
           This format string shows the abbreviated weekday, day, and abbreviated month.
           en_US example: "%a, %b %e" --> "Sat, Oct 31"
           en_GB example: "%a, %e %b" --> "Sat, 31 Oct"
           zh_CN example(?): "%m月%d日 周%a" --> "03月27日 周六" */

        return T_ ("%a, %b %e");

    if (bShowDay)
        /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
           That will fix bug #1001595 for your locale and make the date/time in the upper-right corner of your screen look beautiful :)
           This format string shows the abbreviated weekday.
           zh_CN example(?): "周%a" --> "周六" */

        return T_ ("%a");

    if (bShowDate && bShowYear)
        /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
           That will fix bug #1001595 for your locale and make the date/time in the upper-right corner of your screen look beautiful :)
           This format string shows the day, abbreviated month, and year.
           en_US example: "%b %e %Y" --> "Oct 31 2020"
           en_GB example: "%e %b %Y" --> "31 Oct 2020"
           zh_CN example(?): "%Y年%m月%d日" --> "2020年10月31日" */

        return T_ ("%b %e %Y");

    if (bShowDate)
        /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
           That will fix bug #1001595 for your locale and make the date/time in the upper-right corner of the screen look beautiful :)
           This format string shows the abbreviated month and day.
           en_US example: "%b %e" --> "Mar 27"
           en_GB example: "%e %b" --> "27 Mar"
           zh_CN example(?): "%m月%d日" --> "03月27日" */

        return T_ ("%b %e");

    if (bShowYear)
        /* This strftime(3) format string shows the year. */
        return T_ ("%Y");

    return NULL;
}

static gchar* formatterJoinDateAndTimeFormatStrings (const gchar *sDateFormat, const gchar *sTimeFormat)
{
    if (sDateFormat != NULL && sTimeFormat != NULL)
        return g_strconcat (sDateFormat, "\u2003", sTimeFormat, NULL);

    if (sDateFormat != NULL)
        return g_strdup (sDateFormat);

    return g_strdup (sTimeFormat != NULL ? sTimeFormat : "");
}

static gchar* formatterBuildHeaderFormat (DatetimeFormatter *pFormatter)
{
    DatetimeFormatterPrivate *pPrivate = pFormatter->pPrivate;
    gchar *sCustomFormat = NULL;

    g_object_get (pPrivate->pSettings, SETTINGS_CUSTOM_TIME_FORMAT_S, &sCustomFormat, NULL);

    if (sCustomFormat != NULL && *sCustomFormat != '\0')
        return sCustomFormat;

    g_free (sCustomFormat);

    TimeFormatMode eTimeFormatMode = TIME_FORMAT_MODE_LOCALE_DEFAULT;
    gboolean bShowDay = FALSE;
    gboolean bShowDate = FALSE;
    gboolean bShowYear = FALSE;
    gboolean bShowSeconds = FALSE;
    gboolean bTwelveHour = FALSE;
    const gchar *sDateFormat;
    const gchar *sTimeFormat;

    g_object_get (pPrivate->pSettings,
                  SETTINGS_TIME_FORMAT_S, &eTimeFormatMode,
                  SETTINGS_SHOW_DAY_S, &bShowDay,
                  SETTINGS_SHOW_DATE_S, &bShowDate,
                  SETTINGS_SHOW_YEAR_S, &bShowYear,
                  SETTINGS_SHOW_SECONDS_S, &bShowSeconds,
                  NULL);

    switch (eTimeFormatMode)
    {
    case TIME_FORMAT_MODE_LOCALE_DEFAULT:
        bTwelveHour = is_locale_12h ();

        break;

    case TIME_FORMAT_MODE_24_HOUR:
        bTwelveHour = FALSE;

        break;

    case TIME_FORMAT_MODE_12_HOUR:
    default:
        bTwelveHour = TRUE;

        break;
    }

    sDateFormat = formatterGetDateFormat (bShowDay, bShowDate, bShowDate && bShowYear);
    sTimeFormat = formatterGetDefaultHeaderTimeFormat (bTwelveHour, bShowSeconds);

    return formatterJoinDateAndTimeFormatStrings (sDateFormat, sTimeFormat);
}

static void formatterSetStringProperty (DatetimeFormatter *pFormatter, gchar **pCurrent, const gchar *sValue, GParamSpec *pProperty)
{
    if (g_strcmp0 (*pCurrent, sValue) != 0)
    {
        g_free (*pCurrent);
        *pCurrent = g_strdup (sValue);
        g_object_notify_by_pspec (G_OBJECT (pFormatter), pProperty);
    }
}

static void formatterRestartRelativeTimer (DatetimeFormatter *pFormatter);



static gboolean formatterOnRelativeTimer (gpointer pUserData)
{
    DatetimeFormatter *pFormatter = DATETIME_FORMATTER (pUserData);

    g_object_ref (pFormatter);
    pFormatter->pPrivate->nRelativeTimerId = 0;
    g_signal_emit (pFormatter, g_nSignals[SIGNAL_RELATIVE_FORMAT_CHANGED], 0);
    formatterRestartRelativeTimer (pFormatter);
    g_object_unref (pFormatter);

    return G_SOURCE_REMOVE;
}

static void formatterRestartRelativeTimer (DatetimeFormatter *pFormatter)
{
    DatetimeFormatterPrivate *pPrivate = pFormatter->pPrivate;
    GDateTime *pNow = pPrivate->pGetNow (pPrivate->pUserData);

    formatterClearTimer (&pPrivate->nRelativeTimerId);

    if (pNow == NULL)
        return;

    gint nMinute = g_date_time_get_minute (pNow);
    gint nMinutesToAdd = 15 - (nMinute % 15);
    GDateTime *pNext = g_date_time_add_minutes (pNow, nMinutesToAdd);
    GDateTime *pStartOfNext = g_date_time_add_seconds (pNext, -g_date_time_get_seconds (pNext));
    GTimeSpan nDifference = g_date_time_difference (pStartOfNext, pNow);
    guint nSeconds = (guint) ((nDifference + (G_TIME_SPAN_SECOND - 1)) / G_TIME_SPAN_SECOND);
    gchar *sTimestamp = g_date_time_format (pStartOfNext, "%F %T");

    g_debug ("%s %s the next timestamp rebuild will be at %s", G_STRLOC, G_STRFUNC, sTimestamp);

    g_free (sTimestamp);
    g_date_time_unref (pStartOfNext);
    g_date_time_unref (pNext);

    pPrivate->nRelativeTimerId = g_timeout_add_seconds (nSeconds,
                                                         formatterOnRelativeTimer,
                                                         pFormatter);
    g_date_time_unref (pNow);
}

static void formatterUpdateHeader (DatetimeFormatter *pFormatter);

static gboolean formatterOnHeaderTimer (gpointer pUserData)
{
    DatetimeFormatter *pFormatter = DATETIME_FORMATTER (pUserData);

    pFormatter->pPrivate->nHeaderTimerId = 0;
    formatterUpdateHeader (pFormatter);

    return G_SOURCE_REMOVE;
}

static void formatterUpdateHeader (DatetimeFormatter *pFormatter)
{
    DatetimeFormatterPrivate *pPrivate = pFormatter->pPrivate;
    GDateTime *pNow = pPrivate->pGetNow (pPrivate->pUserData);
    gchar *sHeader = NULL;

    if (pNow != NULL)
    {
        sHeader = g_date_time_format (pNow, pPrivate->sHeaderFormat != NULL ? pPrivate->sHeaderFormat : "");

        if (sHeader == NULL)
            sHeader = g_strdup ("");

        const gchar *sFormat = pPrivate->sHeaderFormat != NULL ? pPrivate->sHeaderFormat : "";

        if (strstr (sFormat, "%s") != NULL || strstr (sFormat, "%S") != NULL ||
            strstr (sFormat, "%T") != NULL || strstr (sFormat, "%X") != NULL ||
            strstr (sFormat, "%c") != NULL)
        {
            gint nIntervalUsec = G_USEC_PER_SEC - g_date_time_get_microsecond (pNow);
            guint nIntervalMsec = (guint) ((nIntervalUsec + 999) / 1000) + 50;

            formatterClearTimer (&pPrivate->nHeaderTimerId);
            pPrivate->nHeaderTimerId = g_timeout_add_full (G_PRIORITY_HIGH,
                                                            nIntervalMsec,
                                                            formatterOnHeaderTimer,
                                                            pFormatter,
                                                            NULL);
        }
        else
            formatterClearTimer (&pPrivate->nHeaderTimerId);

        g_date_time_unref (pNow);
    }
    else
    {
        sHeader = g_strdup ("");
        formatterClearTimer (&pPrivate->nHeaderTimerId);
    }

    formatterSetStringProperty (pFormatter, &pPrivate->sHeader, sHeader, g_pProperties[PROP_HEADER]);
    g_free (sHeader);
}



static void formatterRebuildHeaderFormat (DatetimeFormatter *pFormatter)
{
    DatetimeFormatterPrivate *pPrivate = pFormatter->pPrivate;
    gchar *sHeaderFormat = formatterBuildHeaderFormat (pFormatter);

    formatterSetStringProperty (pFormatter, &pPrivate->sHeaderFormat, sHeaderFormat, g_pProperties[PROP_HEADER_FORMAT]);
    g_free (sHeaderFormat);
    formatterUpdateHeader (pFormatter);
}

static void formatterOnSettingsChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    formatterRebuildHeaderFormat (DATETIME_FORMATTER (pUserData));
}

static void formatterOnClockMinuteChanged (Clock *pClock G_GNUC_UNUSED, gpointer pUserData)
{
    formatterUpdateHeader (DATETIME_FORMATTER (pUserData));
}

static void datetimeFormatterGetProperty (GObject *pObject, guint nPropertyId, GValue *pValue, GParamSpec *pParamSpec)
{
    DatetimeFormatter *pFormatter = DATETIME_FORMATTER (pObject);
    DatetimeFormatterPrivate *pPrivate = pFormatter->pPrivate;

    switch (nPropertyId)
    {
    case PROP_HEADER_FORMAT:
        g_value_set_string (pValue, pPrivate->sHeaderFormat);

        break;

    case PROP_HEADER:
        g_value_set_string (pValue, pPrivate->sHeader);

        break;

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

        break;
    }
}

static void datetimeFormatterDispose (GObject *pObject)
{
    DatetimeFormatter *pFormatter = DATETIME_FORMATTER (pObject);
    DatetimeFormatterPrivate *pPrivate = pFormatter->pPrivate;
    guint i;

    formatterClearTimer (&pPrivate->nHeaderTimerId);
    formatterClearTimer (&pPrivate->nRelativeTimerId);

    if (pPrivate->pSettings != NULL)
    {
        for (i = 0; i < G_N_ELEMENTS (pPrivate->nSettingsNotifyIds); i++)
        {
            if (pPrivate->nSettingsNotifyIds[i] != 0)
                g_signal_handler_disconnect (pPrivate->pSettings, pPrivate->nSettingsNotifyIds[i]);
        }
    }

    if (pPrivate->pClock != NULL && pPrivate->nClockMinuteChangedId != 0)
        g_signal_handler_disconnect (pPrivate->pClock, pPrivate->nClockMinuteChangedId);

    g_clear_object (&pPrivate->pClock);
    g_clear_object (&pPrivate->pSettings);

    G_OBJECT_CLASS (datetimeFormatter_parent_class)->dispose (pObject);
}

static void datetimeFormatterFinalize (GObject *pObject)
{
    DatetimeFormatter *pFormatter = DATETIME_FORMATTER (pObject);
    DatetimeFormatterPrivate *pPrivate = pFormatter->pPrivate;

    g_clear_pointer (&pPrivate->sHeaderFormat, g_free);
    g_clear_pointer (&pPrivate->sHeader, g_free);

    G_OBJECT_CLASS (datetimeFormatter_parent_class)->finalize (pObject);
}

static void datetimeFormatter_class_init (DatetimeFormatterClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->get_property = datetimeFormatterGetProperty;
    pObjectClass->dispose = datetimeFormatterDispose;
    pObjectClass->finalize = datetimeFormatterFinalize;

    g_pProperties[PROP_HEADER_FORMAT] = g_param_spec_string ("header-format",
                                                            "Header format",
                                                            "The time format string for the menu header",
                                                            "",
                                                            G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
    g_pProperties[PROP_HEADER] = g_param_spec_string ("header",
                                                     "Header",
                                                     "The formatted menu header",
                                                     "",
                                                     G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
    g_object_class_install_properties (pObjectClass, N_PROPERTIES, g_pProperties);

    g_nSignals[SIGNAL_RELATIVE_FORMAT_CHANGED] = g_signal_new ("relative-format-changed",
                                                              G_TYPE_FROM_CLASS (pClass),
                                                              G_SIGNAL_RUN_LAST,
                                                              0,
                                                              NULL,
                                                              NULL,
                                                              NULL,
                                                              G_TYPE_NONE,
                                                              0);
}

static void datetimeFormatter_init (DatetimeFormatter *pFormatter)
{
    pFormatter->pPrivate = datetimeFormatter_get_instance_private (pFormatter);
    pFormatter->pPrivate->pSettings = NULL;
    pFormatter->pPrivate->pClock = NULL;
    pFormatter->pPrivate->nClockMinuteChangedId = 0;
    memset (pFormatter->pPrivate->nSettingsNotifyIds, 0, sizeof (pFormatter->pPrivate->nSettingsNotifyIds));
    pFormatter->pPrivate->pGetNow = NULL;
    pFormatter->pPrivate->pUserData = NULL;
    pFormatter->pPrivate->sHeaderFormat = NULL;
    pFormatter->pPrivate->sHeader = NULL;
    pFormatter->pPrivate->nHeaderTimerId = 0;
    pFormatter->pPrivate->nRelativeTimerId = 0;
}

static DatetimeFormatter* formatterNew (Settings *pSettings, DatetimeFormatterGetNowFunc pGetNow, gpointer pUserData)
{
    DatetimeFormatter *pFormatter;

    g_return_val_if_fail (SETTINGS_IS (pSettings), NULL);
    g_return_val_if_fail (pGetNow != NULL, NULL);

    pFormatter = g_object_new (DATETIME_TYPE_FORMATTER, NULL);
    pFormatter->pPrivate->pSettings = g_object_ref (pSettings);
    pFormatter->pPrivate->pGetNow = pGetNow;
    pFormatter->pPrivate->pUserData = pUserData;

    static const gchar *lNotifyProperties[] =
    {
        SETTINGS_SHOW_DAY_S,
        SETTINGS_SHOW_DATE_S,
        SETTINGS_SHOW_YEAR_S,
        SETTINGS_SHOW_SECONDS_S,
        SETTINGS_TIME_FORMAT_S,
        SETTINGS_CUSTOM_TIME_FORMAT_S
    };

    for (guint nIndex = 0; nIndex < G_N_ELEMENTS (lNotifyProperties); nIndex++)
    {
        gchar *sSignal = g_strdup_printf ("notify::%s", lNotifyProperties[nIndex]);
        pFormatter->pPrivate->nSettingsNotifyIds[nIndex] = g_signal_connect (pSettings,
                                                                             sSignal,
                                                                             G_CALLBACK (formatterOnSettingsChanged),
                                                                             pFormatter);
        g_free (sSignal);
    }

    formatterRebuildHeaderFormat (pFormatter);
    formatterRestartRelativeTimer (pFormatter);

    return pFormatter;
}

DatetimeFormatter* datetime_formatter_new (Clock *pClock, Settings *pSettings)
{
    DatetimeFormatter *pFormatter;

    g_return_val_if_fail (IS_CLOCK (pClock), NULL);

    pFormatter = formatterNew (pSettings, formatterGetNowFromClock, pClock);

    if (pFormatter == NULL)
        return NULL;

    pFormatter->pPrivate->pClock = g_object_ref (pClock);
    pFormatter->pPrivate->nClockMinuteChangedId = g_signal_connect (pClock,
                                                                     "minute-changed",
                                                                     G_CALLBACK (formatterOnClockMinuteChanged),
                                                                     pFormatter);

    return pFormatter;
}

DatetimeFormatter* datetime_formatter_new_with_callback (Settings *pSettings, DatetimeFormatterGetNowFunc pGetNow, gpointer pUserData)
{
    return formatterNew (pSettings, pGetNow, pUserData);
}

void datetime_formatter_update (DatetimeFormatter *pFormatter)
{
    g_return_if_fail (DATETIME_IS_FORMATTER (pFormatter));
    formatterUpdateHeader (pFormatter);
}

gchar* datetime_formatter_get_relative_format (DatetimeFormatter *pFormatter, GDateTime *pThenBegin, GDateTime *pThenEnd)
{
    DatetimeFormatterPrivate *pPrivate;
    GDateTime *pNow;
    gchar *sFormat;

    g_return_val_if_fail (DATETIME_IS_FORMATTER (pFormatter), NULL);
    g_return_val_if_fail (pThenBegin != NULL, NULL);

    pPrivate = pFormatter->pPrivate;
    pNow = pPrivate->pGetNow (pPrivate->pUserData);

    if (pNow == NULL)
        return g_strdup ("");

    sFormat = generate_full_format_string_at_time (pNow, pThenBegin, pThenEnd);
    g_date_time_unref (pNow);

    return sFormat != NULL ? sFormat : g_strdup ("");
}
