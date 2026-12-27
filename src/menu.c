#include "menu.h"

#include "date-time.h"

#include <ayatana/common/utils.h>
#include <glib/gi18n.h>

typedef struct
{
    gboolean bGreeter;
    gboolean bLocationsSection;
    GMenu *pMenu;
    GVariant *pSerializedCalendarIcon;
    GSettings *pCommonSettings;
    DatetimeFormatter *pFormatter;
    DatetimeMenuCallbacks cCallbacks;
    gpointer pCallbackData;
    GDestroyNotify pCallbackDataDestroy;
    GPtrArray *lUpcoming;
}
DatetimeMenuPrivate;

struct _DatetimeMenu
{
    GObject cParent;
    DatetimeMenuPrivate *pPrivate;
};

G_DEFINE_TYPE_WITH_PRIVATE (DatetimeMenu, datetimeMenu, G_TYPE_OBJECT)

static DatetimeMenuPrivate* datetimeMenuGetPrivate (DatetimeMenu *pMenu)
{
    return pMenu->pPrivate;
}

static gint datetimeMenuCompareDates (GDateTime *pFirst, GDateTime *pSecond)
{
    if (pFirst == pSecond)
        return 0;

    if (pFirst == NULL)
        return -1;

    if (pSecond == NULL)
        return 1;

    return g_date_time_compare (pFirst, pSecond);
}

static gint datetimeMenuCompareForCulling (gconstpointer pFirstData, gconstpointer pSecondData, gpointer pUserData)
{
    const Appointment *pFirst = *(Appointment * const *) pFirstData;
    const Appointment *pSecond = *(Appointment * const *) pSecondData;
    GDateTime **pDates = pUserData;

    gboolean bFirstLaterToday = datetimeMenuCompareDates (pFirst->pBegin, pDates[0]) >= 0
        || datetimeMenuCompareDates (pFirst->pEnd, pDates[2]) <= 0;
    gboolean bSecondLaterToday = datetimeMenuCompareDates (pSecond->pBegin, pDates[0]) >= 0
        || datetimeMenuCompareDates (pSecond->pEnd, pDates[2]) <= 0;

    if (bFirstLaterToday != bSecondLaterToday)
        return bFirstLaterToday ? -1 : 1;

    gboolean bFirstFullDayToday = datetimeMenuCompareDates (pFirst->pBegin, pDates[1]) <= 0
        && datetimeMenuCompareDates (pDates[2], pFirst->pEnd) <= 0;
    gboolean bSecondFullDayToday = datetimeMenuCompareDates (pSecond->pBegin, pDates[1]) <= 0
        && datetimeMenuCompareDates (pDates[2], pSecond->pEnd) <= 0;

    if (bFirstFullDayToday != bSecondFullDayToday)
        return bFirstFullDayToday ? -1 : 1;

    return datetimeMenuCompareDates (pFirst->pBegin, pSecond->pBegin);
}

static gint datetimeMenuCompareForDisplay (gconstpointer pFirstData, gconstpointer pSecondData, gpointer pUserData G_GNUC_UNUSED)
{
    const Appointment *pFirst = *(Appointment * const *) pFirstData;
    const Appointment *pSecond = *(Appointment * const *) pSecondData;
    gint nComparison = datetimeMenuCompareDates (pFirst->pBegin, pSecond->pBegin);

    if (nComparison != 0)
        return nComparison;

    nComparison = datetimeMenuCompareDates (pFirst->pEnd, pSecond->pEnd);

    if (nComparison != 0)
        return nComparison;

    return g_strcmp0 (pFirst->sSummary, pSecond->sSummary);
}

GPtrArray* datetime_menu_get_display_appointments (const GPtrArray *lAppointments, GDateTime *pNow, guint nMaxItems)
{
    GPtrArray *lResult = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);

    if (lAppointments == NULL || pNow == NULL)
        return lResult;

    for (guint nIndex = 0; nIndex < lAppointments->len; nIndex++)
    {
        const Appointment *pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, nIndex);

        if (pAppointment != NULL && pAppointment->pBegin != NULL && pAppointment->pEnd != NULL
            && g_date_time_compare (pAppointment->pEnd, pNow) >= 0)
            g_ptr_array_add (lResult, appointmentCopy (pAppointment));
    }

    if (lResult->len > nMaxItems)
    {
        GTimeZone *pTimezone = g_date_time_get_timezone (pNow);
        GDateTime *pAfterMinute = g_date_time_add_minutes (pNow, 1);
        GDateTime *pNextMinute = g_date_time_add_seconds (pAfterMinute, -g_date_time_get_seconds (pNow));
        GDateTime *pStartOfDay = datetime_start_of_day (pNow, pTimezone);
        GDateTime *pEndOfDay = datetime_end_of_day (pNow, pTimezone);
        GDateTime *pSortDates[] = { pNextMinute, pStartOfDay, pEndOfDay };

        g_ptr_array_sort_with_data (lResult, datetimeMenuCompareForCulling, pSortDates);
        g_ptr_array_set_size (lResult, nMaxItems);

        g_date_time_unref (pAfterMinute);
        g_date_time_unref (pNextMinute);
        g_date_time_unref (pStartOfDay);
        g_date_time_unref (pEndOfDay);
    }

    g_ptr_array_sort_with_data (lResult, datetimeMenuCompareForDisplay, NULL);

    return lResult;
}

static GMenuModel* datetimeMenuCreateCalendarSection (DatetimeMenu *pMenu)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);
    GMenu *pSectionMenu = g_menu_new ();
    GDateTime *pNow = pPrivate->cCallbacks.get_now (pPrivate->pCallbackData);
    const gchar *sActionName = !pPrivate->bGreeter
        ? "indicator.open-calendar-app" : NULL;
    /* Translators, please edit/rearrange these strftime(3) tokens to suit your locale!
       Format string for the day on the first menu item in the datetime indicator.
       en_US example: "%A, %B %e %Y" --> Saturday, October 31 2020
       en_GB example: "%A, %e %B %Y" --> Saturday, 31 October 2020 */
    gchar *sLabel = pNow != NULL ? g_date_time_format (pNow, _("%A, %e %B %Y")) : g_strdup ("");
    GMenuItem *pItem = g_menu_item_new (sLabel, NULL);

    if (pPrivate->pSerializedCalendarIcon == NULL)
    {
        GIcon *pIcon = g_themed_icon_new_with_default_fallbacks ("calendar");
        pPrivate->pSerializedCalendarIcon = g_icon_serialize (pIcon);
        g_object_unref (pIcon);
    }

    g_menu_item_set_attribute_value (pItem, G_MENU_ATTRIBUTE_ICON, pPrivate->pSerializedCalendarIcon);

    if (sActionName != NULL)
        g_menu_item_set_action_and_target_value (pItem, sActionName, g_variant_new_int64 (0));

    g_menu_append_item (pSectionMenu, pItem);
    g_object_unref (pItem);
    g_free (sLabel);

    pItem = g_menu_item_new ("[calendar]", NULL);
    g_menu_item_set_action_and_target_value (pItem, "indicator.calendar", g_variant_new_int64 (0));
    g_menu_item_set_attribute (pItem, "x-ayatana-type", "s", "org.ayatana.indicator.calendar");

    if (sActionName != NULL)
        g_menu_item_set_attribute (pItem, "activation-action", "s", sActionName);

    g_menu_append_item (pSectionMenu, pItem);
    g_object_unref (pItem);

    g_clear_pointer (&pNow, g_date_time_unref);

    return G_MENU_MODEL (pSectionMenu);
}

static void datetimeMenuAddAppointments (DatetimeMenu *pMenu, GMenu *pSectionMenu)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);
    GHashTable *dAdded = g_hash_table_new (g_str_hash, g_str_equal);
    const gint nMaxAppointments = 5;
    const gchar *sActionName = NULL;

    if (!pPrivate->bGreeter
        && pPrivate->cCallbacks.has_calendar_app (pPrivate->pCallbackData))
        sActionName = "indicator.open-appointment";

    for (guint nIndex = 0; pPrivate->lUpcoming != NULL && nIndex < pPrivate->lUpcoming->len; nIndex++)
    {
        const Appointment *pAppointment = g_ptr_array_index (pPrivate->lUpcoming, nIndex);

        const gchar *sUid = pAppointment != NULL && pAppointment->sUid != NULL
            ? pAppointment->sUid : "";

        if (pAppointment == NULL || g_hash_table_contains (dAdded, sUid))
            continue;

        if (g_menu_model_get_n_items (G_MENU_MODEL (pSectionMenu)) >= nMaxAppointments)
            break;

        g_hash_table_add (dAdded, (gpointer) sUid);

        gchar *sFormat = datetime_formatter_get_relative_format (pPrivate->pFormatter,
                                                                   pAppointment->pBegin,
                                                                   pAppointment->pEnd);
        gint64 nUnixTime = g_date_time_to_unix (pAppointment->pBegin);
        gchar *sSummary = g_strdup (pAppointment->sSummary != NULL ? pAppointment->sSummary : "");
        ayatana_common_utils_ellipsize (sSummary);

        GMenuItem *pItem = g_menu_item_new (sSummary, NULL);
        g_menu_item_set_attribute (pItem, "x-ayatana-time", "x", nUnixTime);
        g_menu_item_set_attribute (pItem, "x-ayatana-time-format", "s", sFormat != NULL ? sFormat : "");
        g_menu_item_set_attribute (pItem, "x-ayatana-type", "s", "org.ayatana.indicator.appointment");

        if (pAppointment->sColor != NULL && pAppointment->sColor[0] != '\0')
            g_menu_item_set_attribute (pItem, "x-ayatana-color", "s", pAppointment->sColor);

        if (sActionName != NULL)
        {
            GVariant *pTarget = g_variant_new ("(sx)",
                                               pAppointment->sUid != NULL ? pAppointment->sUid : "",
                                               nUnixTime);
            g_menu_item_set_action_and_target_value (pItem, sActionName, pTarget);
        }

        g_menu_append_item (pSectionMenu, pItem);
        g_object_unref (pItem);
        g_free (sSummary);
        g_free (sFormat);
    }

    g_hash_table_unref (dAdded);
}

static GMenuModel* datetimeMenuCreateAppointmentsSection (DatetimeMenu *pMenu)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);
    GMenu *pSectionMenu = g_menu_new ();

    if (!pPrivate->bGreeter)
    {
        datetimeMenuAddAppointments (pMenu, pSectionMenu);

        if (pPrivate->cCallbacks.has_calendar_app (pPrivate->pCallbackData))
        {
            GMenuItem *pItem = g_menu_item_new (_("Add Event…"), NULL);
            g_menu_item_set_action_and_target_value (pItem,
                                                     "indicator.open-calendar-app",
                                                     g_variant_new_int64 (0));
            g_menu_append_item (pSectionMenu, pItem);
            g_object_unref (pItem);
        }
    }

    return G_MENU_MODEL (pSectionMenu);
}

static GMenuModel* datetimeMenuCreateLocationsSection (DatetimeMenu *pMenu)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);
    GMenu *pSectionMenu = g_menu_new ();

    if (!pPrivate->bGreeter)
    {
        GDateTime *pNow = pPrivate->cCallbacks.get_now (pPrivate->pCallbackData);
        GPtrArray *lLocations = pPrivate->cCallbacks.get_locations (pPrivate->pCallbackData);

        for (guint nIndex = 0; lLocations != NULL && nIndex < lLocations->len; nIndex++)
        {
            const DatetimeLocation *pLocation = g_ptr_array_index (lLocations, nIndex);
            const gchar *sTimezone = datetime_location_get_timezone (pLocation);
            const gchar *sName = datetime_location_get_name (pLocation);
            GTimeZone *pTimezone = g_time_zone_new_identifier (sTimezone);

            if (pTimezone == NULL)
                continue;

            GDateTime *pZoneNow = pNow != NULL ? g_date_time_to_timezone (pNow, pTimezone) : NULL;
            gchar *sFormat = pZoneNow != NULL
                ? datetime_formatter_get_relative_format (pPrivate->pFormatter, pZoneNow, NULL)
                : g_strdup ("");
            GMenuItem *pItem = g_menu_item_new (sName, NULL);

            g_menu_item_set_action_and_target_value (pItem,
                                                     "indicator.set-location",
                                                     g_variant_new_string (sTimezone));
            g_menu_item_set_attribute (pItem, "x-ayatana-type", "s", "org.ayatana.indicator.location");
            g_menu_item_set_attribute (pItem, "x-ayatana-timezone", "s", sTimezone);
            g_menu_item_set_attribute (pItem, "x-ayatana-time-format", "s", sFormat != NULL ? sFormat : "");
            g_menu_append_item (pSectionMenu, pItem);

            g_object_unref (pItem);
            g_free (sFormat);
            g_clear_pointer (&pZoneNow, g_date_time_unref);
            g_time_zone_unref (pTimezone);
        }

        g_clear_pointer (&lLocations, g_ptr_array_unref);
        g_clear_pointer (&pNow, g_date_time_unref);
    }

    return G_MENU_MODEL (pSectionMenu);
}

static GMenuModel* datetimeMenuCreateSettingsSection (DatetimeMenu *pMenu)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);
    GMenu *pSectionMenu = g_menu_new ();

    if (!pPrivate->bGreeter)
        g_menu_append (pSectionMenu, _("Time and Date Settings…"), "indicator.open-settings-app");

    return G_MENU_MODEL (pSectionMenu);
}

static void datetimeMenuUpdateSection (DatetimeMenu *pMenu, DatetimeMenuSection eSection)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);
    GMenuModel *pModel = NULL;
    gint nPosition = -1;

    if (pPrivate->bGreeter)
    {
        if (eSection != DATETIME_MENU_SECTION_CALENDAR)
            return;

        nPosition = 0;
    }
    else
    {
        switch (eSection)
        {
            case DATETIME_MENU_SECTION_CALENDAR:
                nPosition = 0;

                break;

            case DATETIME_MENU_SECTION_APPOINTMENTS:
                nPosition = 1;

                break;

            case DATETIME_MENU_SECTION_LOCATIONS:
                pModel = datetimeMenuCreateLocationsSection (pMenu);

                if (g_menu_model_get_n_items (pModel) == 0)
                {
                    g_object_unref (pModel);

                    if (pPrivate->bLocationsSection)
                    {
                        g_menu_remove (pPrivate->pMenu, 2);
                        pPrivate->bLocationsSection = FALSE;
                    }

                    return;
                }

                if (pPrivate->bLocationsSection)
                    g_menu_remove (pPrivate->pMenu, 2);

                g_menu_insert_section (pPrivate->pMenu, 2, NULL, pModel);
                pPrivate->bLocationsSection = TRUE;
                g_object_unref (pModel);
                return;

            case DATETIME_MENU_SECTION_SETTINGS:
                nPosition = pPrivate->bLocationsSection ? 3 : 2;

                break;

            default:
                g_warn_if_reached ();
                return;
        }
    }

    switch (eSection)
    {
        case DATETIME_MENU_SECTION_CALENDAR:
            pModel = datetimeMenuCreateCalendarSection (pMenu);

            break;
        case DATETIME_MENU_SECTION_APPOINTMENTS:
            pModel = datetimeMenuCreateAppointmentsSection (pMenu);

            break;
        case DATETIME_MENU_SECTION_SETTINGS:
            pModel = datetimeMenuCreateSettingsSection (pMenu);

            break;
        default:
            g_warn_if_reached ();

            break;
    }

    if (pModel != NULL)
    {
        g_menu_remove (pPrivate->pMenu, nPosition);
        g_menu_insert_section (pPrivate->pMenu, nPosition, NULL, pModel);
        g_object_unref (pModel);
    }
}

void datetime_menu_update_upcoming (DatetimeMenu *pMenu)
{
    DatetimeMenuPrivate *pPrivate;
    GDateTime *pNow;
    GDateTime *pMonth;
    GDateTime *pBegin;
    GPtrArray *lAppointments;
    GPtrArray *lDisplayed;
    gboolean bChanged = FALSE;

    g_return_if_fail (DATETIME_IS_MENU (pMenu));

    pPrivate = datetimeMenuGetPrivate (pMenu);
    pNow = pPrivate->cCallbacks.get_now (pPrivate->pCallbackData);
    pMonth = pPrivate->cCallbacks.getCalendarMonth (pPrivate->pCallbackData);

    if (pNow == NULL || pMonth == NULL)
    {
        g_clear_pointer (&pNow, g_date_time_unref);
        g_clear_pointer (&pMonth, g_date_time_unref);
        return;
    }

    if (datetime_is_same_day (pNow, pMonth))
        pBegin = g_date_time_ref (pNow);

    else
        pBegin = datetime_start_of_day (pMonth, g_date_time_get_timezone (pMonth));

    lAppointments = pPrivate->cCallbacks.getUpcomingAppointments (pPrivate->pCallbackData);
    lDisplayed = datetime_menu_get_display_appointments (lAppointments, pBegin, 5);

    if (lAppointments != NULL)
        g_ptr_array_unref (lAppointments);

    if (pPrivate->lUpcoming == NULL || pPrivate->lUpcoming->len != lDisplayed->len)
        bChanged = TRUE;

    else
    {
        for (guint nIndex = 0; nIndex < lDisplayed->len; nIndex++)
        {
            if (!appointmentEqual (g_ptr_array_index (pPrivate->lUpcoming, nIndex),
                                             g_ptr_array_index (lDisplayed, nIndex)))
            {
                bChanged = TRUE;

                break;
            }
        }
    }

    if (bChanged)
    {
        g_clear_pointer (&pPrivate->lUpcoming, g_ptr_array_unref);
        pPrivate->lUpcoming = lDisplayed;
        datetimeMenuUpdateSection (pMenu, DATETIME_MENU_SECTION_APPOINTMENTS);
    }
    else
        g_ptr_array_unref (lDisplayed);

    g_date_time_unref (pBegin);
    g_date_time_unref (pMonth);
    g_date_time_unref (pNow);
}

void datetime_menu_update_clock_date (DatetimeMenu *pMenu)
{
    g_return_if_fail (DATETIME_IS_MENU (pMenu));

    datetimeMenuUpdateSection (pMenu, DATETIME_MENU_SECTION_CALENDAR);
    datetimeMenuUpdateSection (pMenu, DATETIME_MENU_SECTION_LOCATIONS);
}

void datetime_menu_update_locations (DatetimeMenu *pMenu)
{
    g_return_if_fail (DATETIME_IS_MENU (pMenu));

    datetimeMenuUpdateSection (pMenu, DATETIME_MENU_SECTION_LOCATIONS);
}

static void datetimeMenuOnFormatterHeaderFormatChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_locations (DATETIME_MENU (pUserData));
}

static void datetimeMenuOnFormatterRelativeFormatChanged (DatetimeFormatter *pFormatter G_GNUC_UNUSED, gpointer pUserData)
{
    DatetimeMenu *pMenu = DATETIME_MENU (pUserData);
    datetimeMenuUpdateSection (pMenu, DATETIME_MENU_SECTION_APPOINTMENTS);
    datetimeMenuUpdateSection (pMenu, DATETIME_MENU_SECTION_LOCATIONS);
}

static void datetimeMenuOnStringLengthChanged (GSettings *pSettings G_GNUC_UNUSED, gchar *pKey G_GNUC_UNUSED, gpointer pUserData)
{
    datetimeMenuUpdateSection (DATETIME_MENU (pUserData), DATETIME_MENU_SECTION_APPOINTMENTS);
}

static void datetimeMenuCreateGmenu (DatetimeMenu *pMenu)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);

    pPrivate->pMenu = g_menu_new ();

    gint nSections = pPrivate->bGreeter ? 1 : DATETIME_MENU_SECTION_COUNT - 1;

    for (gint nSection = 0; nSection < nSections; nSection++)
    {
        GMenuItem *pItem = g_menu_item_new (NULL, NULL);
        g_menu_append_item (pPrivate->pMenu, pItem);
        g_object_unref (pItem);
    }
}

static void datetime_menu_dispose (GObject *pObject)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (DATETIME_MENU (pObject));

    g_clear_object (&pPrivate->pMenu);
    g_clear_object (&pPrivate->pCommonSettings);
    g_clear_object (&pPrivate->pFormatter);
    g_clear_pointer (&pPrivate->pSerializedCalendarIcon, g_variant_unref);
    g_clear_pointer (&pPrivate->lUpcoming, g_ptr_array_unref);

    G_OBJECT_CLASS (datetimeMenu_parent_class)->dispose (pObject);
}

static void datetime_menu_finalize (GObject *pObject)
{
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (DATETIME_MENU (pObject));

    if (pPrivate->pCallbackDataDestroy != NULL)
        pPrivate->pCallbackDataDestroy (pPrivate->pCallbackData);

    G_OBJECT_CLASS (datetimeMenu_parent_class)->finalize (pObject);
}

static void datetimeMenu_class_init (DatetimeMenuClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->dispose = datetime_menu_dispose;
    pObjectClass->finalize = datetime_menu_finalize;
}

static void datetimeMenu_init (DatetimeMenu *pMenu)
{
    pMenu->pPrivate = datetimeMenu_get_instance_private (pMenu);
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);
    pPrivate->lUpcoming = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);
}

DatetimeMenu* datetime_menu_new (gboolean bGreeter, DatetimeFormatter *pFormatter, const DatetimeMenuCallbacks *pCallbacks, gpointer pCallbackData, GDestroyNotify pCallbackDataDestroy)
{
    g_return_val_if_fail (DATETIME_IS_FORMATTER (pFormatter), NULL);
    g_return_val_if_fail (pCallbacks != NULL, NULL);
    g_return_val_if_fail (pCallbacks->get_now != NULL, NULL);
    g_return_val_if_fail (pCallbacks->getCalendarMonth != NULL, NULL);
    g_return_val_if_fail (pCallbacks->getUpcomingAppointments != NULL, NULL);
    g_return_val_if_fail (pCallbacks->get_locations != NULL, NULL);
    g_return_val_if_fail (pCallbacks->has_calendar_app != NULL, NULL);

    DatetimeMenu *pMenu = g_object_new (DATETIME_TYPE_MENU, NULL);
    DatetimeMenuPrivate *pPrivate = datetimeMenuGetPrivate (pMenu);

    pPrivate->bGreeter = bGreeter;
    pPrivate->pFormatter = g_object_ref (pFormatter);
    pPrivate->cCallbacks = *pCallbacks;
    pPrivate->pCallbackData = pCallbackData;
    pPrivate->pCallbackDataDestroy = pCallbackDataDestroy;
    pPrivate->pCommonSettings = g_settings_new ("org.ayatana.appindicator");

    datetimeMenuCreateGmenu (pMenu);

    for (gint nSection = 0; nSection < DATETIME_MENU_SECTION_COUNT; nSection++)
        datetimeMenuUpdateSection (pMenu, nSection);

    g_signal_connect_object (pFormatter,
                             "notify::header-format",
                             G_CALLBACK (datetimeMenuOnFormatterHeaderFormatChanged),
                             pMenu,
                             0);
    g_signal_connect_object (pFormatter,
                             "relative-format-changed",
                             G_CALLBACK (datetimeMenuOnFormatterRelativeFormatChanged),
                             pMenu,
                             0);
    g_signal_connect_object (pPrivate->pCommonSettings,
                             "changed::max-menu-text-length",
                             G_CALLBACK (datetimeMenuOnStringLengthChanged),
                             pMenu,
                             0);

    datetime_menu_update_upcoming (pMenu);

    return pMenu;
}

GMenuModel* datetime_menu_get_model (DatetimeMenu *pMenu)
{
    g_return_val_if_fail (DATETIME_IS_MENU (pMenu), NULL);

    return G_MENU_MODEL (datetimeMenuGetPrivate (pMenu)->pMenu);
}
