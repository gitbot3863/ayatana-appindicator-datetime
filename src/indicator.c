#include "indicator.h"

#include "actions.h"
#include "clock.h"
#include "engine-eds.h"
#include "formatter.h"
#include "locations.h"
#include "menu.h"
#include "planner.h"
#include "settings.h"
#include "timezone.h"
#include "date-time.h"

#include <glib/gi18n.h>

struct _IndicatorDatetimePrivate
{
    AppIndicator *pIndicator;
    Settings *pSettings;
    DatetimeTimezone *pTimezone;
    Clock *pClock;
    DatetimeLocations *pLocations;
    DatetimeEdsEngine *pEngine;
    DatetimeRangePlanner *pCalendarPlanner;
    DatetimeRangePlanner *pUpcomingPlanner;
    GDateTime *pCalendarMonth;
    Actions *pActions;
    DatetimeFormatter *pFormatter;
    DatetimeMenu *pMenu;
    gboolean bGreeter;
};

typedef struct
{
    DatetimeEdsEngine *pEngine;
    DatetimeTimezone *pTimezone;
}
EngineContext;

G_DEFINE_TYPE_WITH_PRIVATE (IndicatorDatetime, indicatorDatetime, G_TYPE_OBJECT)

static void engineContextFree (gpointer pUserData)
{
    EngineContext *pContext = pUserData;

    g_clear_object (&pContext->pEngine);
    g_clear_object (&pContext->pTimezone);
    g_free (pContext);
}

static void engineContextFetchAppointments (gpointer pUserData, GDateTime *pBegin, GDateTime *pEnd, DatetimePlannerAppointmentsReadyFunc pCallback, gpointer pCallbackData)
{
    EngineContext *pContext = pUserData;

    if (pContext->pEngine == NULL)
    {
        GPtrArray *lAppointments = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);
        pCallback (lAppointments, pCallbackData);
        return;
    }

    datetime_eds_engine_get_appointments (pContext->pEngine,
                                          pBegin,
                                          pEnd,
                                          pContext->pTimezone,
                                          pCallback,
                                          pCallbackData);
}

static void indicatorDatetimeOnEngineChanged (DatetimeEdsEngine *pEngine G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_range_planner_schedule_rebuild (DATETIME_RANGE_PLANNER (pUserData));
}

static DatetimeRangePlanner* indicatorDatetimeCreatePlanner (IndicatorDatetime *pSelf)
{
    EngineContext *pContext = g_new0 (EngineContext, 1);
    pContext->pEngine = pSelf->pPrivate->pEngine != NULL ? g_object_ref (pSelf->pPrivate->pEngine) : NULL;
    pContext->pTimezone = g_object_ref (pSelf->pPrivate->pTimezone);

    DatetimeRangePlanner *pPlanner = datetime_range_planner_new (pSelf->pPrivate->pTimezone,
                                                                  engineContextFetchAppointments,
                                                                  pContext,
                                                                  engineContextFree);

    if (pSelf->pPrivate->pEngine != NULL)
        g_signal_connect_object (pSelf->pPrivate->pEngine,
                                 "changed",
                                 G_CALLBACK (indicatorDatetimeOnEngineChanged),
                                 pPlanner,
                                 0);

    return pPlanner;
}

static void indicatorDatetimeSetCalendarMonthRange (IndicatorDatetime *pSelf, GDateTime *pDate)
{
    GTimeZone *pTimezone = g_date_time_get_timezone (pDate);
    GDateTime *pBegin = datetime_start_of_month (pDate, pTimezone);
    GDateTime *pEnd = datetime_end_of_month (pDate, pTimezone);

    datetime_range_planner_set_range (pSelf->pPrivate->pCalendarPlanner, pBegin, pEnd);

    g_date_time_unref (pBegin);
    g_date_time_unref (pEnd);
}

static void indicatorDatetimeSetUpcomingRange (IndicatorDatetime *pSelf, GDateTime *pDate)
{
    GTimeZone *pTimezone = g_date_time_get_timezone (pDate);
    GDateTime *pBegin = datetime_start_of_day (pDate, pTimezone);
    GDateTime *pEnd = g_date_time_add_months (pBegin, 1);

    datetime_range_planner_set_range (pSelf->pPrivate->pUpcomingPlanner, pBegin, pEnd);

    g_date_time_unref (pBegin);
    g_date_time_unref (pEnd);
}

static GPtrArray* indicatorDatetimeCopyAppointments (const GPtrArray *lAppointments)
{
    GPtrArray *lCopy = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);

    for (guint nIndex = 0; lAppointments != NULL && nIndex < lAppointments->len; nIndex++)
    {
        const Appointment *pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, nIndex);
        g_ptr_array_add (lCopy, appointmentCopy (pAppointment));
    }

    return lCopy;
}

static GDateTime* indicatorDatetimeGetLocaltime (gpointer pUserData)
{
    IndicatorDatetime *pSelf = INDICATOR_DATETIME (pUserData);
    GDateTime *pNow = clockGetLocaltime (pSelf->pPrivate->pClock);

    return pNow;
}

static GDateTime* indicatorDatetimeGetCalendarMonth (gpointer pUserData)
{
    IndicatorDatetime *pSelf = INDICATOR_DATETIME (pUserData);
    GDateTime *pMonth = NULL;

    if (pSelf->pPrivate->pCalendarMonth != NULL)
        pMonth = g_date_time_ref (pSelf->pPrivate->pCalendarMonth);

    return pMonth;
}

static GPtrArray* indicatorDatetimeGetCalendarAppointments (gpointer pUserData)
{
    IndicatorDatetime *pSelf = INDICATOR_DATETIME (pUserData);
    const GPtrArray *lAppointments = datetime_range_planner_get_appointments (pSelf->pPrivate->pCalendarPlanner);
    GPtrArray *lCopy = indicatorDatetimeCopyAppointments (lAppointments);

    return lCopy;
}

static GPtrArray* indicatorDatetimeGetUpcomingAppointments (gpointer pUserData)
{
    IndicatorDatetime *pSelf = INDICATOR_DATETIME (pUserData);
    const GPtrArray *lAppointments = datetime_range_planner_get_appointments (pSelf->pPrivate->pUpcomingPlanner);
    GPtrArray *lCopy = indicatorDatetimeCopyAppointments (lAppointments);

    return lCopy;
}

static void indicatorDatetimeSetCalendarDate (gpointer pUserData, GDateTime *pDate, gboolean bUpdateCalendar)
{
    IndicatorDatetime *pSelf = INDICATOR_DATETIME (pUserData);

    if (pDate == NULL)
        return;

    if (bUpdateCalendar)
    {
        g_clear_pointer (&pSelf->pPrivate->pCalendarMonth, g_date_time_unref);
        pSelf->pPrivate->pCalendarMonth = g_date_time_ref (pDate);
        indicatorDatetimeSetCalendarMonthRange (pSelf, pDate);
        actionsUpdateCalendarState (pSelf->pPrivate->pActions);
    }

    indicatorDatetimeSetUpcomingRange (pSelf, pDate);
    if (pSelf->pPrivate->pMenu != NULL)
        datetime_menu_update_upcoming (pSelf->pPrivate->pMenu);
}

static void indicatorDatetimeOpenCalendar (GDateTime *pDate)
{
    gchar *sCommand = actionsOpenCalendarApp (pDate);

    g_free (sCommand);
}

static void indicatorDatetimeOpenAppointment (gpointer pUserData G_GNUC_UNUSED, const Appointment *pAppointment G_GNUC_UNUSED, GDateTime *pDate)
{
    indicatorDatetimeOpenCalendar (pDate);
}

static void indicatorDatetimeOpenCalendarApp (gpointer pUserData G_GNUC_UNUSED, GDateTime *pDate)
{
    indicatorDatetimeOpenCalendar (pDate);
}

static void indicatorDatetimeOpenSettingsApp (gpointer pUserData G_GNUC_UNUSED)
{
    gchar *sCommand = actionsOpenSettingsApp ();

    g_free (sCommand);
}

static void indicatorDatetimeSetLocation (gpointer pUserData G_GNUC_UNUSED, const gchar *sTimezone)
{
    actionsSetLocation (sTimezone);
}

static GPtrArray* indicatorDatetimeMenuGetLocations (gpointer pUserData)
{
    IndicatorDatetime *pSelf = INDICATOR_DATETIME (pUserData);
    GPtrArray *lLocations = datetime_locations_get_items (pSelf->pPrivate->pLocations);
    GPtrArray *lCopy = g_ptr_array_new_with_free_func ((GDestroyNotify) datetime_location_free);

    for (guint nIndex = 0; lLocations != NULL && nIndex < lLocations->len; nIndex++)
    {
        const DatetimeLocation *pLocation = g_ptr_array_index (lLocations, nIndex);
        g_ptr_array_add (lCopy, datetime_location_copy (pLocation));
    }

    g_ptr_array_unref (lLocations);

    return lCopy;
}

static gboolean indicatorDatetimeMenuHasCalendarApp (gpointer pUserData G_GNUC_UNUSED)
{
    gboolean bHasCalendarApp = actionsHasCalendarApp ();

    return bHasCalendarApp;
}

static void indicatorDatetimeOnMonthAppointmentsChanged (DatetimeRangePlanner *pPlanner G_GNUC_UNUSED, gpointer pUserData)
{
    actionsUpdateCalendarState (ACTIONS (pUserData));
}

static void indicatorDatetimeOnMenuUpcomingChanged (DatetimeRangePlanner *pPlanner G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_upcoming (DATETIME_MENU (pUserData));
}

static void indicatorDatetimeOnMenuClockDateChanged (Clock *pClock G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_clock_date (DATETIME_MENU (pUserData));
}

static void indicatorDatetimeOnMenuClockMinuteChanged (Clock *pClock G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_upcoming (DATETIME_MENU (pUserData));
}

static void indicatorDatetimeOnMenuLocationsChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_locations (DATETIME_MENU (pUserData));
}

static void indicatorDatetimeUpdateLabel (IndicatorDatetime *pSelf)
{
    gchar *sHeader = NULL;

    if (pSelf->pPrivate->pIndicator == NULL || pSelf->pPrivate->pFormatter == NULL)
        return;

    g_object_get (pSelf->pPrivate->pFormatter, "header", &sHeader, NULL);
    app_indicator_set_label (pSelf->pPrivate->pIndicator, sHeader, sHeader);
    g_free (sHeader);
}

static void indicatorDatetimeOnHeaderChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    indicatorDatetimeUpdateLabel (INDICATOR_DATETIME (pUserData));
}

static void onDispose (GObject *pObject)
{
    IndicatorDatetime *pSelf = INDICATOR_DATETIME (pObject);

    g_clear_object (&pSelf->pPrivate->pIndicator);
    g_clear_object (&pSelf->pPrivate->pMenu);
    g_clear_object (&pSelf->pPrivate->pActions);
    g_clear_object (&pSelf->pPrivate->pFormatter);
    g_clear_object (&pSelf->pPrivate->pUpcomingPlanner);
    g_clear_object (&pSelf->pPrivate->pCalendarPlanner);

    if (pSelf->pPrivate->pEngine != NULL)
        datetime_eds_engine_shutdown (pSelf->pPrivate->pEngine);

    g_clear_object (&pSelf->pPrivate->pEngine);
    g_clear_pointer (&pSelf->pPrivate->pCalendarMonth, g_date_time_unref);
    g_clear_object (&pSelf->pPrivate->pLocations);
    g_clear_object (&pSelf->pPrivate->pClock);
    g_clear_object (&pSelf->pPrivate->pTimezone);
    g_clear_object (&pSelf->pPrivate->pSettings);

    G_OBJECT_CLASS (indicatorDatetime_parent_class)->dispose (pObject);
}

static void indicatorDatetime_init (IndicatorDatetime *pSelf)
{
    pSelf->pPrivate = indicatorDatetime_get_instance_private (pSelf);

    const gchar *sUser = g_get_user_name ();
    gint nUserComp = g_strcmp0 (sUser, "lightdm");
    pSelf->pPrivate->bGreeter = nUserComp == 0;
}

static void indicatorDatetime_class_init (IndicatorDatetimeClass *pClass)
{
    G_OBJECT_CLASS (pClass)->dispose = onDispose;
}

IndicatorDatetime* indicator_datetime_new (void)
{
    GError *pError = NULL;
    GDBusConnection *pSystemBus = g_bus_get_sync (G_BUS_TYPE_SYSTEM, NULL, &pError);

    if (pSystemBus == NULL)
    {
        g_critical ("Unable to get system bus: %s", pError != NULL ? pError->message : "Unknown error");
        g_clear_error (&pError);

        return NULL;
    }

    IndicatorDatetime *pSelf = g_object_new (INDICATOR_DATETIME_TYPE, NULL);

    ActionsCallbacks cActionCallbacks = { 0 };
    DatetimeMenuCallbacks cMenuCallbacks = { 0 };
    GDateTime *pNow = NULL;

    pSelf->pPrivate->pSettings = settings_new_live ();
    pSelf->pPrivate->pTimezone = DATETIME_TIMEZONE (datetime_timedated_timezone_new (pSystemBus));
    pSelf->pPrivate->pClock = clock_new (pSelf->pPrivate->pTimezone);
    pSelf->pPrivate->pLocations = datetime_settings_locations_new (pSelf->pPrivate->pSettings);

    pNow = clockGetLocaltime (pSelf->pPrivate->pClock);
    pSelf->pPrivate->pCalendarMonth = g_date_time_ref (pNow);

    if (!pSelf->pPrivate->bGreeter)
        pSelf->pPrivate->pEngine = datetime_eds_engine_new ();

    pSelf->pPrivate->pCalendarPlanner = indicatorDatetimeCreatePlanner (pSelf);
    pSelf->pPrivate->pUpcomingPlanner = indicatorDatetimeCreatePlanner (pSelf);
    indicatorDatetimeSetCalendarMonthRange (pSelf, pNow);
    indicatorDatetimeSetUpcomingRange (pSelf, pNow);
    g_date_time_unref (pNow);

    cActionCallbacks.getLocalTime = indicatorDatetimeGetLocaltime;
    cActionCallbacks.getCalendarMonth = indicatorDatetimeGetCalendarMonth;
    cActionCallbacks.getCalendarAppointments = indicatorDatetimeGetCalendarAppointments;
    cActionCallbacks.getUpcomingAppointments = indicatorDatetimeGetUpcomingAppointments;
    cActionCallbacks.setCalendarDate = indicatorDatetimeSetCalendarDate;
    cActionCallbacks.openAppointment = indicatorDatetimeOpenAppointment;
    cActionCallbacks.openCalendarApp = indicatorDatetimeOpenCalendarApp;
    cActionCallbacks.openSettingsApp = indicatorDatetimeOpenSettingsApp;
    cActionCallbacks.setLocation = indicatorDatetimeSetLocation;

    pSelf->pPrivate->pActions = actions_new (pSelf->pPrivate->pSettings, &cActionCallbacks, pSelf, NULL);
    g_signal_connect_object (pSelf->pPrivate->pCalendarPlanner,
                             "appointments-changed",
                             G_CALLBACK (indicatorDatetimeOnMonthAppointmentsChanged),
                             pSelf->pPrivate->pActions,
                             0);

    pSelf->pPrivate->pFormatter = datetime_formatter_new (pSelf->pPrivate->pClock, pSelf->pPrivate->pSettings);

    cMenuCallbacks.get_now = indicatorDatetimeGetLocaltime;
    cMenuCallbacks.getCalendarMonth = indicatorDatetimeGetCalendarMonth;
    cMenuCallbacks.getUpcomingAppointments = indicatorDatetimeGetUpcomingAppointments;
    cMenuCallbacks.get_locations = indicatorDatetimeMenuGetLocations;
    cMenuCallbacks.has_calendar_app = indicatorDatetimeMenuHasCalendarApp;

    pSelf->pPrivate->pMenu = datetime_menu_new (pSelf->pPrivate->bGreeter,
                                                pSelf->pPrivate->pFormatter,
                                                &cMenuCallbacks,
                                                pSelf,
                                                NULL);

    g_signal_connect_object (pSelf->pPrivate->pUpcomingPlanner,
                             "appointments-changed",
                             G_CALLBACK (indicatorDatetimeOnMenuUpcomingChanged),
                             pSelf->pPrivate->pMenu,
                             0);
    g_signal_connect_object (pSelf->pPrivate->pClock,
                             "date-changed",
                             G_CALLBACK (indicatorDatetimeOnMenuClockDateChanged),
                             pSelf->pPrivate->pMenu,
                             0);
    g_signal_connect_object (pSelf->pPrivate->pClock,
                             "minute-changed",
                             G_CALLBACK (indicatorDatetimeOnMenuClockMinuteChanged),
                             pSelf->pPrivate->pMenu,
                             0);
    g_signal_connect_object (pSelf->pPrivate->pLocations,
                             "notify::items",
                             G_CALLBACK (indicatorDatetimeOnMenuLocationsChanged),
                             pSelf->pPrivate->pMenu,
                             0);
    g_signal_connect_object (pSelf->pPrivate->pFormatter,
                             "notify::header",
                             G_CALLBACK (indicatorDatetimeOnHeaderChanged),
                             pSelf,
                             0);

    pSelf->pPrivate->pIndicator = app_indicator_new (
                                               "ayatana-appindicator-datetime",
                                               "ayatana-appindicator-datetime",
                                               APP_INDICATOR_CATEGORY_SYSTEM_SERVICES);
    app_indicator_set_menu (pSelf->pPrivate->pIndicator, G_MENU (datetime_menu_get_model (pSelf->pPrivate->pMenu)));
    app_indicator_set_actions (pSelf->pPrivate->pIndicator, G_SIMPLE_ACTION_GROUP (actionsGetActionGroup (pSelf->pPrivate->pActions)));
    app_indicator_set_tooltip (pSelf->pPrivate->pIndicator,
                               NULL,
                               NULL,
                               _("Time and date settings, quick calendar access"));
    app_indicator_set_title (pSelf->pPrivate->pIndicator, _("Date and Time"));
    app_indicator_set_icon (pSelf->pPrivate->pIndicator,
                            "ayatana-appindicator-datetime",
                            _("Date and time"));
    indicatorDatetimeUpdateLabel (pSelf);
    app_indicator_set_status (pSelf->pPrivate->pIndicator, APP_INDICATOR_STATUS_ACTIVE);
    app_indicator_set_ordering_index (pSelf->pPrivate->pIndicator, 20);
    app_indicator_set_icon_visible (pSelf->pPrivate->pIndicator, FALSE);
    g_object_unref (pSystemBus);

    return pSelf;
}
