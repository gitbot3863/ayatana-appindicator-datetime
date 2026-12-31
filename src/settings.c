#include "settings.h"

typedef struct
{
    GSettings *pBackend;
    TimeFormatMode eTimeFormatMode;
    gchar *sCustomTimeFormat;
    gboolean bShowSeconds;
    gboolean bShowDay;
    gboolean bShowDate;
    gboolean bShowYear;
    gboolean bShowWeekNumbers;
    gchar **lLocations;
}
SettingsPrivate;

struct _Settings
{
    GObject cParent;
    SettingsPrivate *pPrivate;
};

enum
{
    PROP_0,
    PROP_TIME_FORMAT,
    PROP_CUSTOM_TIME_FORMAT,
    PROP_SHOW_SECONDS,
    PROP_SHOW_DAY,
    PROP_SHOW_DATE,
    PROP_SHOW_YEAR,
    PROP_SHOW_WEEK_NUMBERS,
    PROP_LOCATIONS,
    N_PROPERTIES
};

static GParamSpec *m_lProperties[N_PROPERTIES];

G_DEFINE_TYPE (Settings, settings, G_TYPE_OBJECT)

GType time_format_mode_get_type (void)
{
    static gsize nType = 0;

    if (g_once_init_enter (&nType))
    {
        static const GEnumValue values[] =
        {
            { TIME_FORMAT_MODE_LOCALE_DEFAULT, "TIME_FORMAT_MODE_LOCALE_DEFAULT", "locale-default" },
            { TIME_FORMAT_MODE_12_HOUR, "TIME_FORMAT_MODE_12_HOUR", "12-hour" },
            { TIME_FORMAT_MODE_24_HOUR, "TIME_FORMAT_MODE_24_HOUR", "24-hour" },
            { 0, NULL, NULL }
        };

        GType eType = g_enum_register_static ("TimeFormatMode", values);
        g_once_init_leave (&nType, eType);
    }

    return nType;
}

static void settings_get_property (GObject *pObject, guint nPropertyId, GValue *pValue, GParamSpec *pParamSpec)
{
    Settings *pSettings = SETTINGS (pObject);
    SettingsPrivate *pPrivate = pSettings->pPrivate;

    switch (nPropertyId)
    {
    case PROP_TIME_FORMAT:
        g_value_set_enum (pValue, pPrivate->eTimeFormatMode);

        break;

    case PROP_CUSTOM_TIME_FORMAT:
        g_value_set_string (pValue, pPrivate->sCustomTimeFormat);

        break;

    case PROP_SHOW_SECONDS:
        g_value_set_boolean (pValue, pPrivate->bShowSeconds);

        break;

    case PROP_SHOW_DAY:
        g_value_set_boolean (pValue, pPrivate->bShowDay);

        break;

    case PROP_SHOW_DATE:
        g_value_set_boolean (pValue, pPrivate->bShowDate);

        break;

    case PROP_SHOW_YEAR:
        g_value_set_boolean (pValue, pPrivate->bShowYear);

        break;

    case PROP_SHOW_WEEK_NUMBERS:
        g_value_set_boolean (pValue, pPrivate->bShowWeekNumbers);

        break;

    case PROP_LOCATIONS:
        g_value_set_boxed (pValue, pPrivate->lLocations);

        break;

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

        break;
    }
}

static void settings_set_property (GObject *pObject, guint nPropertyId, const GValue *pValue, GParamSpec *pParamSpec)
{
    Settings *pSettings = SETTINGS (pObject);
    SettingsPrivate *pPrivate = pSettings->pPrivate;

    switch (nPropertyId)
    {
    case PROP_TIME_FORMAT:
        pPrivate->eTimeFormatMode = g_value_get_enum (pValue);

        break;

    case PROP_CUSTOM_TIME_FORMAT:
        g_free (pPrivate->sCustomTimeFormat);
        pPrivate->sCustomTimeFormat = g_value_dup_string (pValue);

        break;

    case PROP_SHOW_SECONDS:
        pPrivate->bShowSeconds = g_value_get_boolean (pValue);

        break;

    case PROP_SHOW_DAY:
        pPrivate->bShowDay = g_value_get_boolean (pValue);

        break;

    case PROP_SHOW_DATE:
        pPrivate->bShowDate = g_value_get_boolean (pValue);

        break;

    case PROP_SHOW_YEAR:
        pPrivate->bShowYear = g_value_get_boolean (pValue);

        break;

    case PROP_SHOW_WEEK_NUMBERS:
        pPrivate->bShowWeekNumbers = g_value_get_boolean (pValue);

        break;

    case PROP_LOCATIONS:
        g_strfreev (pPrivate->lLocations);
        pPrivate->lLocations = g_value_dup_boxed (pValue);

        break;

    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (pObject, nPropertyId, pParamSpec);

        break;
    }
}

static void settings_finalize (GObject *pObject)
{
    Settings *pSettings = SETTINGS (pObject);
    SettingsPrivate *pPrivate = pSettings->pPrivate;

    g_clear_object (&pPrivate->pBackend);
    g_clear_pointer (&pPrivate->sCustomTimeFormat, g_free);
    g_clear_pointer (&pPrivate->lLocations, g_strfreev);
    g_clear_pointer (&pSettings->pPrivate, g_free);

    G_OBJECT_CLASS (settings_parent_class)->finalize (pObject);
}

static void settings_class_init (SettingsClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->get_property = settings_get_property;
    pObjectClass->set_property = settings_set_property;
    pObjectClass->finalize = settings_finalize;

    m_lProperties[PROP_TIME_FORMAT] = g_param_spec_enum (SETTINGS_TIME_FORMAT_S,
                                                       "Time format",
                                                       "The preferred time format",
                                                       TIME_TYPE_FORMAT_MODE,
                                                       TIME_FORMAT_MODE_LOCALE_DEFAULT,
                                                       G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_CUSTOM_TIME_FORMAT] = g_param_spec_string (SETTINGS_CUSTOM_TIME_FORMAT_S,
                                                                 "Custom time format",
                                                                 "The custom strftime format",
                                                                 "",
                                                                 G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_SHOW_SECONDS] = g_param_spec_boolean (SETTINGS_SHOW_SECONDS_S,
                                                            "Show seconds",
                                                            "Whether seconds are shown",
                                                            FALSE,
                                                            G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_SHOW_DAY] = g_param_spec_boolean (SETTINGS_SHOW_DAY_S,
                                                       "Show day",
                                                       "Whether the day of the week is shown",
                                                       FALSE,
                                                       G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_SHOW_DATE] = g_param_spec_boolean (SETTINGS_SHOW_DATE_S,
                                                        "Show date",
                                                        "Whether the date is shown",
                                                        FALSE,
                                                        G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_SHOW_YEAR] = g_param_spec_boolean (SETTINGS_SHOW_YEAR_S,
                                                        "Show year",
                                                        "Whether the year is shown",
                                                        FALSE,
                                                        G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_SHOW_WEEK_NUMBERS] = g_param_spec_boolean (SETTINGS_SHOW_WEEK_NUMBERS_S,
                                                                "Show week numbers",
                                                                "Whether calendar week numbers are shown",
                                                                FALSE,
                                                                G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
    m_lProperties[PROP_LOCATIONS] = g_param_spec_boxed (SETTINGS_LOCATIONS_S,
                                                      "Locations",
                                                      "The configured locations",
                                                      G_TYPE_STRV,
                                                      G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (pObjectClass, N_PROPERTIES, m_lProperties);
}

static void settings_init (Settings *pSettings)
{
    pSettings->pPrivate = g_new0 (SettingsPrivate, 1);
    SettingsPrivate *pPrivate = pSettings->pPrivate;

    pPrivate->sCustomTimeFormat = g_strdup ("");
    pPrivate->lLocations = g_new0 (gchar *, 1);
}

Settings* settings_new (void)
{
    Settings *pSettings = g_object_new (SETTINGS_TYPE, NULL);

    return pSettings;
}

Settings* settings_new_live (void)
{
    Settings *pSettings = settings_new ();
    SettingsPrivate *pPrivate = pSettings->pPrivate;

    pPrivate->pBackend = g_settings_new (SETTINGS_INTERFACE);

    g_settings_bind (pPrivate->pBackend, SETTINGS_TIME_FORMAT_S, G_OBJECT (pSettings), SETTINGS_TIME_FORMAT_S, G_SETTINGS_BIND_DEFAULT);
    g_settings_bind (pPrivate->pBackend, SETTINGS_CUSTOM_TIME_FORMAT_S, G_OBJECT (pSettings), SETTINGS_CUSTOM_TIME_FORMAT_S, G_SETTINGS_BIND_DEFAULT);
    g_settings_bind (pPrivate->pBackend, SETTINGS_SHOW_SECONDS_S, G_OBJECT (pSettings), SETTINGS_SHOW_SECONDS_S, G_SETTINGS_BIND_DEFAULT);
    g_settings_bind (pPrivate->pBackend, SETTINGS_SHOW_DAY_S, G_OBJECT (pSettings), SETTINGS_SHOW_DAY_S, G_SETTINGS_BIND_DEFAULT);
    g_settings_bind (pPrivate->pBackend, SETTINGS_SHOW_DATE_S, G_OBJECT (pSettings), SETTINGS_SHOW_DATE_S, G_SETTINGS_BIND_DEFAULT);
    g_settings_bind (pPrivate->pBackend, SETTINGS_SHOW_YEAR_S, G_OBJECT (pSettings), SETTINGS_SHOW_YEAR_S, G_SETTINGS_BIND_DEFAULT);
    g_settings_bind (pPrivate->pBackend, SETTINGS_SHOW_WEEK_NUMBERS_S, G_OBJECT (pSettings), SETTINGS_SHOW_WEEK_NUMBERS_S, G_SETTINGS_BIND_DEFAULT);
    g_settings_bind (pPrivate->pBackend, SETTINGS_LOCATIONS_S, G_OBJECT (pSettings), SETTINGS_LOCATIONS_S, G_SETTINGS_BIND_DEFAULT);

    return pSettings;
}
