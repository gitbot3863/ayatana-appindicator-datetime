#include "formatter.h"
#include "utils.h"

G_DEFINE_TYPE_WITH_PRIVATE (Formatter, formatter, G_TYPE_OBJECT)

enum
{
    PROP_0,
    PROP_HEADER_FORMAT,
    PROP_HEADER,
    N_PROPERTIES
};

enum
{
    SIGNAL_RELATIVE_FORMAT_CHANGED,
    N_SIGNALS
};

static GParamSpec *m_lProperties[N_PROPERTIES];
static guint m_lSignals[N_SIGNALS];
static void restartRelativeTimer (Formatter *self);
static void updateHeader (Formatter *self);

static GDateTime* getNowFromClock (gpointer pUserData)
{
    Clock *pClock = CLOCK (pUserData);

    return clockGetLocaltime (pClock);
}

static void clearTimer (guint *pTimerId)
{
    if (*pTimerId != 0)
    {
        g_source_remove (*pTimerId);
        *pTimerId = 0;
    }
}

static void setStringProperty (Formatter *self, gchar **pCurrent, const gchar *sValue, GParamSpec *pProperty)
{
    gint nComp = g_strcmp0 (*pCurrent, sValue);

    if (nComp != 0)
    {
        g_free (*pCurrent);
        *pCurrent = g_strdup (sValue);
        g_object_notify_by_pspec (G_OBJECT (self), pProperty);
    }
}

static gboolean onRelativeTimer (gpointer pUserData)
{
    Formatter *self = FORMATTER (pUserData);

    g_object_ref (self);
    self->pPrivate->nRelativeTimerId = 0;
    g_signal_emit (self, m_lSignals[SIGNAL_RELATIVE_FORMAT_CHANGED], 0);
    restartRelativeTimer (self);
    g_object_unref (self);

    return G_SOURCE_REMOVE;
}

static void restartRelativeTimer (Formatter *self)
{
    GDateTime *pNow = self->pPrivate->pGetNow (self->pPrivate->pUserData);
    clearTimer (&self->pPrivate->nRelativeTimerId);

    if (pNow == NULL)
    {
        return;
    }

    gint nMinute = g_date_time_get_minute (pNow);
    gint nMinutesToAdd = 15 - (nMinute % 15);
    GDateTime *pNext = g_date_time_add_minutes (pNow, nMinutesToAdd);
    gdouble fSeconds = g_date_time_get_seconds (pNext);
    GDateTime *pStartOfNext = g_date_time_add_seconds (pNext, -fSeconds);
    GTimeSpan nDifference = g_date_time_difference (pStartOfNext, pNow);
    guint nSeconds = (guint) ((nDifference + (G_TIME_SPAN_SECOND - 1)) / G_TIME_SPAN_SECOND);
    gchar *sTimestamp = g_date_time_format (pStartOfNext, "%F %T");

    g_debug ("%s %s the next timestamp rebuild will be at %s", G_STRLOC, G_STRFUNC, sTimestamp);

    g_free (sTimestamp);
    g_date_time_unref (pStartOfNext);
    g_date_time_unref (pNext);

    self->pPrivate->nRelativeTimerId = g_timeout_add_seconds (nSeconds, onRelativeTimer, self);
    g_date_time_unref (pNow);
}

static gboolean onHeaderTimer (gpointer pUserData)
{
    Formatter *self = FORMATTER (pUserData);

    self->pPrivate->nHeaderTimerId = 0;
    updateHeader (self);

    return G_SOURCE_REMOVE;
}

static void updateHeader (Formatter *self)
{
    GDateTime *pNow = self->pPrivate->pGetNow (self->pPrivate->pUserData);
    gchar *sHeader = NULL;

    if (pNow != NULL)
    {
        sHeader = g_date_time_format (pNow, self->pPrivate->sHeaderFormat != NULL ? self->pPrivate->sHeaderFormat : "");

        if (sHeader == NULL)
        {
            sHeader = g_strdup ("");
        }

        const gchar *sFormat = self->pPrivate->sHeaderFormat != NULL ? self->pPrivate->sHeaderFormat : "";
        const gchar *sMatch1 = strstr (sFormat, "%s");
        const gchar *sMatch2 = strstr (sFormat, "%S");
        const gchar *sMatch3 = strstr (sFormat, "%T");
        const gchar *sMatch4 = strstr (sFormat, "%X");
        const gchar *sMatch5 = strstr (sFormat, "%c");

        if (sMatch1 != NULL || sMatch2 != NULL || sMatch3 != NULL || sMatch4 != NULL || sMatch5 != NULL)
        {
            clearTimer (&self->pPrivate->nHeaderTimerId);
            gint nMicro = g_date_time_get_microsecond (pNow);
            guint nIntervalMsec = (guint) (((G_USEC_PER_SEC - nMicro) + 999) / 1000) + 50;
            self->pPrivate->nHeaderTimerId = g_timeout_add_full (G_PRIORITY_HIGH, nIntervalMsec, onHeaderTimer, self, NULL);
        }
        else
        {
            clearTimer (&self->pPrivate->nHeaderTimerId);
        }

        g_date_time_unref (pNow);
    }
    else
    {
        sHeader = g_strdup ("");
        clearTimer (&self->pPrivate->nHeaderTimerId);
    }

    setStringProperty (self, &self->pPrivate->sHeader, sHeader, m_lProperties[PROP_HEADER]);
    g_free (sHeader);
}

static void rebuildHeaderFormat (Formatter *self)
{
    gchar *sCustomFormat = NULL;
    g_object_get (self->pPrivate->pSettings, SETTINGS_CUSTOM_TIME_FORMAT_S, &sCustomFormat, NULL);
    gchar *sHeaderFormat = NULL;

    if (sCustomFormat != NULL && *sCustomFormat != '\0')
    {
        sHeaderFormat = sCustomFormat;
    }
    else
    {
        g_free (sCustomFormat);

        TimeFormatMode eTimeFormatMode = TIME_FORMAT_MODE_LOCALE_DEFAULT;
        gboolean bShowDay = FALSE;
        gboolean bShowDate = FALSE;
        gboolean bShowYear = FALSE;
        gboolean bShowSeconds = FALSE;
        g_object_get (self->pPrivate->pSettings, SETTINGS_TIME_FORMAT_S, &eTimeFormatMode, SETTINGS_SHOW_DAY_S, &bShowDay, SETTINGS_SHOW_DATE_S, &bShowDate, SETTINGS_SHOW_YEAR_S, &bShowYear, SETTINGS_SHOW_SECONDS_S, &bShowSeconds, NULL);
        gboolean bTwelveHour = FALSE;

        switch (eTimeFormatMode)
        {
            case TIME_FORMAT_MODE_LOCALE_DEFAULT:
            {
                bTwelveHour = is_locale_12h ();

                break;
            }
            case TIME_FORMAT_MODE_24_HOUR:
            {
                bTwelveHour = FALSE;

                break;
            }
            case TIME_FORMAT_MODE_12_HOUR:
            default:
            {
                bTwelveHour = TRUE;

                break;
            }
        }

        const gchar *sDateFormat = NULL;

        if (bShowDay && bShowDate && bShowYear)
        {
            /* TRANSLATORS: Please edit/rearrange these strftime(3) tokens to suit your locale!
               This format string shows the abbreviated weekday, day, abbreviated month, and year.
               en_US example: "%a, %b %e %Y" --> "Sat, Oct 31 2020"
               en_GB example: "%a, %e %b %Y" --> "Sat, 31 Oct 2020"
               zh_CN example(?): "%Y年%m月%d日 周%a" --> "2020年10月31日 周六" */

            sDateFormat = T_ ("%a, %b %e %Y");
        }
        else if (bShowDay && bShowDate)
        {
            /* TRANSLATORS: Please edit/rearrange these strftime(3) tokens to suit your locale!
               This format string shows the abbreviated weekday, day, and abbreviated month.
               en_US example: "%a, %b %e" --> "Sat, Oct 31"
               en_GB example: "%a, %e %b" --> "Sat, 31 Oct"
               zh_CN example(?): "%m月%d日 周%a" --> "03月27日 周六" */

            sDateFormat = T_ ("%a, %b %e");
        }
        else if (bShowDay)
        {
            /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
               This format string shows the abbreviated weekday.
               zh_CN example(?): "周%a" --> "周六" */

            sDateFormat = T_ ("%a");
        }
        else if (bShowDate && bShowYear)
        {
            /* TRANSLATORS: Please edit/rearrange these strftime(3) tokens to suit your locale!
               This format string shows the day, abbreviated month, and year.
               en_US example: "%b %e %Y" --> "Oct 31 2020"
               en_GB example: "%e %b %Y" --> "31 Oct 2020"
               zh_CN example(?): "%Y年%m月%d日" --> "2020年10月31日" */

            sDateFormat = T_ ("%b %e %Y");
        }
        else if (bShowDate)
        {
            /* TRANSLATORS: Please edit/rearrange these strftime(3) tokens to suit your locale!
               This format string shows the abbreviated month and day.
               en_US example: "%b %e" --> "Mar 27"
               en_GB example: "%e %b" --> "27 Mar"
               zh_CN example(?): "%m月%d日" --> "03月27日" */

            sDateFormat = T_ ("%b %e");
        }

        const gchar *sTimeFormat = NULL;

        if (bTwelveHour && bShowSeconds)
        {
            /* TRANSLATORS: a strftime(3) format for 12hr time w/seconds */
            sTimeFormat = T_ ("%l:%M:%S %p");
        }
        else if (bTwelveHour)
        {
            /* TRANSLATORS: a strftime(3) format for 12hr time */
            sTimeFormat = T_ ("%l:%M %p");
        }
        else if (bShowSeconds)
        {
            /* TRANSLATORS: a strftime(3) format for 24hr time w/seconds */
            sTimeFormat = T_ ("%H:%M:%S");
        }
        else
        {
            /* TRANSLATORS: a strftime(3) format for 24hr time */
            sTimeFormat = T_ ("%H:%M");
        }

        gchar *sFormat = NULL;

        if (sDateFormat != NULL && sTimeFormat != NULL)
        {
            sFormat = g_strconcat (sDateFormat, "\u2003", sTimeFormat, NULL);

            sHeaderFormat = sFormat;
        }
        else if (sDateFormat != NULL)
        {
            sFormat = g_strdup (sDateFormat);

            sHeaderFormat = sFormat;
        }
        else
        {
            sFormat = g_strdup (sTimeFormat != NULL ? sTimeFormat : "");

            sHeaderFormat = sFormat;
        }
    }

    setStringProperty (self, &self->pPrivate->sHeaderFormat, sHeaderFormat, m_lProperties[PROP_HEADER_FORMAT]);
    g_free (sHeaderFormat);
    updateHeader (self);
}

static void onSettingsChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    rebuildHeaderFormat (FORMATTER (pUserData));
}

static void onClockMinuteChanged (Clock *pClock G_GNUC_UNUSED, gpointer pUserData)
{
    updateHeader (FORMATTER (pUserData));
}

static void getProperty (GObject *pObject, guint nPropertyId, GValue *pValue, GParamSpec *pParamSpec)
{
    Formatter *self = FORMATTER (pObject);

    switch (nPropertyId)
    {
        case PROP_HEADER_FORMAT:
        {
            g_value_set_string (pValue, self->pPrivate->sHeaderFormat);

            break;
        }
        case PROP_HEADER:
        {
            g_value_set_string (pValue, self->pPrivate->sHeader);

            break;
        }
        default:
        {
            G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

            break;
        }
    }
}

static void dispose (GObject *pObject)
{
    Formatter *self = FORMATTER (pObject);

    clearTimer (&self->pPrivate->nHeaderTimerId);
    clearTimer (&self->pPrivate->nRelativeTimerId);

    if (self->pPrivate->pSettings != NULL)
    {
        for (guint i = 0; i < G_N_ELEMENTS (self->pPrivate->nSettingsNotifyIds); i++)
        {
            if (self->pPrivate->nSettingsNotifyIds[i] != 0)
            {
                g_signal_handler_disconnect (self->pPrivate->pSettings, self->pPrivate->nSettingsNotifyIds[i]);
            }
        }
    }

    if (self->pPrivate->pClock != NULL && self->pPrivate->nClockMinuteChangedId != 0)
    {
        g_signal_handler_disconnect (self->pPrivate->pClock, self->pPrivate->nClockMinuteChangedId);
    }

    g_clear_object (&self->pPrivate->pClock);
    g_clear_object (&self->pPrivate->pSettings);

    G_OBJECT_CLASS (formatter_parent_class)->dispose (pObject);
}

static void finalize (GObject *pObject)
{
    Formatter *self = FORMATTER (pObject);

    g_clear_pointer (&self->pPrivate->sHeaderFormat, g_free);
    g_clear_pointer (&self->pPrivate->sHeader, g_free);

    G_OBJECT_CLASS (formatter_parent_class)->finalize (pObject);
}

static void formatter_class_init (FormatterClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->get_property = getProperty;
    pObjectClass->dispose = dispose;
    pObjectClass->finalize = finalize;

    m_lProperties[PROP_HEADER_FORMAT] = g_param_spec_string ("header-format", "Header format", "The time format string for the menu header", "", G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_HEADER] = g_param_spec_string ("header", "Header", "The formatted menu header", "", G_PARAM_READABLE | G_PARAM_EXPLICIT_NOTIFY | G_PARAM_STATIC_STRINGS);
    g_object_class_install_properties (pObjectClass, N_PROPERTIES, m_lProperties);

    m_lSignals[SIGNAL_RELATIVE_FORMAT_CHANGED] = g_signal_new ("relative-format-changed", G_TYPE_FROM_CLASS (pClass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void formatter_init (Formatter *self)
{
    self->pPrivate = formatter_get_instance_private (self);
    self->pPrivate->pSettings = NULL;
    self->pPrivate->pClock = NULL;
    self->pPrivate->nClockMinuteChangedId = 0;
    memset (self->pPrivate->nSettingsNotifyIds, 0, sizeof (self->pPrivate->nSettingsNotifyIds));
    self->pPrivate->pGetNow = NULL;
    self->pPrivate->pUserData = NULL;
    self->pPrivate->sHeaderFormat = NULL;
    self->pPrivate->sHeader = NULL;
    self->pPrivate->nHeaderTimerId = 0;
    self->pPrivate->nRelativeTimerId = 0;
}

static Formatter* new (Settings *pSettings, FormatterGetNow pGetNow, gpointer pUserData)
{
    g_return_val_if_fail (IS_SETTINGS (pSettings), NULL);
    g_return_val_if_fail (pGetNow != NULL, NULL);

    Formatter *self = g_object_new (FORMATTER_TYPE, NULL);
    self->pPrivate->pSettings = g_object_ref (pSettings);
    self->pPrivate->pGetNow = pGetNow;
    self->pPrivate->pUserData = pUserData;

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
        self->pPrivate->nSettingsNotifyIds[nIndex] = g_signal_connect (pSettings, sSignal, G_CALLBACK (onSettingsChanged), self);
        g_free (sSignal);
    }

    rebuildHeaderFormat (self);
    restartRelativeTimer (self);

    return self;
}

Formatter* formatter_new (Clock *pClock, Settings *pSettings)
{
    g_return_val_if_fail (IS_CLOCK (pClock), NULL);

    Formatter *self = new (pSettings, getNowFromClock, pClock);

    if (self == NULL)
    {
        return NULL;
    }

    self->pPrivate->pClock = g_object_ref (pClock);
    self->pPrivate->nClockMinuteChangedId = g_signal_connect (pClock, "minute-changed", G_CALLBACK (onClockMinuteChanged), self);

    return self;
}

Formatter* formatterNewWithCallback (Settings *pSettings, FormatterGetNow pGetNow, gpointer pUserData)
{
    return new (pSettings, pGetNow, pUserData);
}

gchar* formatterGetRelativeFormat (Formatter *self, GDateTime *pThenBegin, GDateTime *pThenEnd)
{
    g_return_val_if_fail (IS_FORMATTER (self), NULL);
    g_return_val_if_fail (pThenBegin != NULL, NULL);

    GDateTime *pNow = self->pPrivate->pGetNow (self->pPrivate->pUserData);

    if (pNow == NULL)
    {
        return g_strdup ("");
    }

    gchar *sFormat = generate_full_format_string_at_time (pNow, pThenBegin, pThenEnd);
    g_date_time_unref (pNow);
    gchar *sRelative = NULL;

    if (sFormat != NULL)
    {
        sRelative = sFormat;
    }
    else
    {
        sRelative = g_strdup ("");
    }

    return sRelative;
}
