#include <glib/gi18n.h>
#include "indicator.h"
#include "date-time.h"

G_DEFINE_TYPE_WITH_PRIVATE (IndicatorDatetime, indicatorDatetime, G_TYPE_OBJECT)

typedef struct
{
    EdsEngine *pEngine;
    DatetimeTimezone *pTimezone;
}
EngineContext;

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

    edsEngineGetAppointments (pContext->pEngine, pBegin, pEnd, pContext->pTimezone, pCallback, pCallbackData);
}

static void onEngineChanged (EdsEngine *pEngine G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_range_planner_schedule_rebuild (DATETIME_RANGE_PLANNER (pUserData));
}

static DatetimeRangePlanner* createPlanner (IndicatorDatetime *self)
{
    EngineContext *pContext = g_new0 (EngineContext, 1);
    pContext->pEngine = NULL;

    if (self->pPrivate->pEngine != NULL)
    {
        pContext->pEngine = g_object_ref (self->pPrivate->pEngine);
    }

    pContext->pTimezone = g_object_ref (self->pPrivate->pTimezone);

    DatetimeRangePlanner *pPlanner = datetime_range_planner_new (self->pPrivate->pTimezone, engineContextFetchAppointments, pContext, engineContextFree);

    if (self->pPrivate->pEngine != NULL)
    {
        g_signal_connect_object (self->pPrivate->pEngine, "changed", G_CALLBACK (onEngineChanged), pPlanner, 0);
    }

    return pPlanner;
}

static void setCalendarMonthRange (IndicatorDatetime *self, GDateTime *pDate)
{
    GTimeZone *pTimezone = g_date_time_get_timezone (pDate);
    GDateTime *pBegin = datetimeStartOfMonth (pDate, pTimezone);
    GDateTime *pEnd = datetimeEndOfMonth (pDate, pTimezone);

    datetime_range_planner_set_range (self->pPrivate->pCalendarPlanner, pBegin, pEnd);

    g_date_time_unref (pBegin);
    g_date_time_unref (pEnd);
}

static void setUpcomingRange (IndicatorDatetime *self, GDateTime *pDate)
{
    GTimeZone *pTimezone = g_date_time_get_timezone (pDate);
    GDateTime *pBegin = datetimeStartOfDay (pDate, pTimezone);
    GDateTime *pEnd = g_date_time_add_months (pBegin, 1);

    datetime_range_planner_set_range (self->pPrivate->pUpcomingPlanner, pBegin, pEnd);

    g_date_time_unref (pBegin);
    g_date_time_unref (pEnd);
}

static GPtrArray* copyAppointments (const GPtrArray *lAppointments)
{
    GPtrArray *lCopy = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);

    for (guint nIndex = 0; lAppointments != NULL && nIndex < lAppointments->len; nIndex++)
    {
        const Appointment *pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, nIndex);
        g_ptr_array_add (lCopy, appointmentCopy (pAppointment));
    }

    return lCopy;
}

static GDateTime* getLocaltime (gpointer pUserData)
{
    IndicatorDatetime *self = INDICATOR_DATETIME (pUserData);
    GDateTime *pNow = clockGetLocaltime (self->pPrivate->pClock);

    return pNow;
}

static GDateTime* getCalendarMonth (gpointer pUserData)
{
    IndicatorDatetime *self = INDICATOR_DATETIME (pUserData);
    GDateTime *pMonth = NULL;

    if (self->pPrivate->pCalendarMonth != NULL)
    {
        pMonth = g_date_time_ref (self->pPrivate->pCalendarMonth);
    }

    return pMonth;
}

static GPtrArray* getCalendarAppointments (gpointer pUserData)
{
    IndicatorDatetime *self = INDICATOR_DATETIME (pUserData);
    const GPtrArray *lAppointments = datetime_range_planner_get_appointments (self->pPrivate->pCalendarPlanner);
    GPtrArray *lCopy = copyAppointments (lAppointments);

    return lCopy;
}

static GPtrArray* getUpcomingAppointments (gpointer pUserData)
{
    IndicatorDatetime *self = INDICATOR_DATETIME (pUserData);
    const GPtrArray *lAppointments = datetime_range_planner_get_appointments (self->pPrivate->pUpcomingPlanner);
    GPtrArray *lCopy = copyAppointments (lAppointments);

    return lCopy;
}

static void setCalendarDate (gpointer pUserData, GDateTime *pDate, gboolean bUpdateCalendar)
{
    IndicatorDatetime *self = INDICATOR_DATETIME (pUserData);

    if (pDate == NULL)
    {
        return;
    }

    if (bUpdateCalendar)
    {
        g_clear_pointer (&self->pPrivate->pCalendarMonth, g_date_time_unref);
        self->pPrivate->pCalendarMonth = g_date_time_ref (pDate);
        setCalendarMonthRange (self, pDate);
        actionsUpdateCalendarState (self->pPrivate->pActions);
    }

    setUpcomingRange (self, pDate);

    if (self->pPrivate->pMenu != NULL)
    {
        datetime_menu_update_upcoming (self->pPrivate->pMenu);
    }
}

static void openCalendar (GDateTime *pDate)
{
    gchar *sCommand = actionsOpenCalendarApp (pDate);

    g_free (sCommand);
}

static void openAppointment (gpointer pUserData G_GNUC_UNUSED, const Appointment *pAppointment G_GNUC_UNUSED, GDateTime *pDate)
{
    openCalendar (pDate);
}

static void openCalendarApp (gpointer pUserData G_GNUC_UNUSED, GDateTime *pDate)
{
    openCalendar (pDate);
}

static void openSettingsApp (gpointer pUserData G_GNUC_UNUSED)
{
    gchar *sCommand = actionsOpenSettingsApp ();

    g_free (sCommand);
}

static void setLocation (gpointer pUserData G_GNUC_UNUSED, const gchar *sTimezone)
{
    actionsSetLocation (sTimezone);
}

static GPtrArray* menuGetLocations (gpointer pUserData)
{
    IndicatorDatetime *self = INDICATOR_DATETIME (pUserData);
    GPtrArray *lLocations = locationsGetItems (self->pPrivate->pLocations);
    GPtrArray *lCopy = g_ptr_array_new_with_free_func ((GDestroyNotify) locationFree);

    for (guint nIndex = 0; lLocations != NULL && nIndex < lLocations->len; nIndex++)
    {
        const Location *pLocation = g_ptr_array_index (lLocations, nIndex);
        g_ptr_array_add (lCopy, locationCopy (pLocation));
    }

    g_ptr_array_unref (lLocations);

    return lCopy;
}

static gboolean menuHasCalendarApp (gpointer pUserData G_GNUC_UNUSED)
{
    gboolean bHasCalendarApp = actionsHasCalendarApp ();

    return bHasCalendarApp;
}

static void onMonthAppointmentsChanged (DatetimeRangePlanner *pPlanner G_GNUC_UNUSED, gpointer pUserData)
{
    actionsUpdateCalendarState (ACTIONS (pUserData));
}

static void onMenuUpcomingChanged (DatetimeRangePlanner *pPlanner G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_upcoming (DATETIME_MENU (pUserData));
}

static void onMenuClockDateChanged (Clock *pClock G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_clock_date (DATETIME_MENU (pUserData));
}

static void onMenuClockMinuteChanged (Clock *pClock G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_upcoming (DATETIME_MENU (pUserData));
}

static void onMenuLocationsChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    datetime_menu_update_locations (DATETIME_MENU (pUserData));
}

static void updateLabel (IndicatorDatetime *self)
{
    if (self->pPrivate->pIndicator == NULL || self->pPrivate->pFormatter == NULL)
    {
        return;
    }

    gchar *sHeader = NULL;
    g_object_get (self->pPrivate->pFormatter, "header", &sHeader, NULL);
    app_indicator_set_label (self->pPrivate->pIndicator, sHeader, sHeader);
    g_free (sHeader);
}

static void onHeaderChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    updateLabel (INDICATOR_DATETIME (pUserData));
}

static void dispose (GObject *pObject)
{
    IndicatorDatetime *self = INDICATOR_DATETIME (pObject);

    g_clear_object (&self->pPrivate->pIndicator);
    g_clear_object (&self->pPrivate->pMenu);
    g_clear_object (&self->pPrivate->pActions);
    g_clear_object (&self->pPrivate->pFormatter);
    g_clear_object (&self->pPrivate->pUpcomingPlanner);
    g_clear_object (&self->pPrivate->pCalendarPlanner);

    if (self->pPrivate->pEngine != NULL)
    {
        edsEngineShutdown (self->pPrivate->pEngine);
    }

    g_clear_object (&self->pPrivate->pEngine);
    g_clear_pointer (&self->pPrivate->pCalendarMonth, g_date_time_unref);
    g_clear_object (&self->pPrivate->pLocations);
    g_clear_object (&self->pPrivate->pClock);
    g_clear_object (&self->pPrivate->pTimezone);
    g_clear_object (&self->pPrivate->pSettings);

    G_OBJECT_CLASS (indicatorDatetime_parent_class)->dispose (pObject);
}

static void indicatorDatetime_init (IndicatorDatetime *self)
{
    self->pPrivate = indicatorDatetime_get_instance_private (self);

    const gchar *sUser = g_get_user_name ();
    gint nUserComp = g_strcmp0 (sUser, "lightdm");
    self->pPrivate->bGreeter = nUserComp == 0;
}

static void indicatorDatetime_class_init (IndicatorDatetimeClass *pClass)
{
    G_OBJECT_CLASS (pClass)->dispose = dispose;
}

IndicatorDatetime* indicatorDatetime_new (void)
{
    GError *pError = NULL;
    GDBusConnection *pSystemBus = g_bus_get_sync (G_BUS_TYPE_SYSTEM, NULL, &pError);

    if (pSystemBus == NULL)
    {
        g_critical ("Unable to get system bus: %s", pError != NULL ? pError->message : "Unknown error");
        g_clear_error (&pError);

        return NULL;
    }

    IndicatorDatetime *self = g_object_new (INDICATOR_DATETIME_TYPE, NULL);

    self->pPrivate->pSettings = settings_new_live ();
    self->pPrivate->pTimezone = DATETIME_TIMEZONE (datetime_timedated_timezone_new (pSystemBus));
    self->pPrivate->pClock = clock_new (self->pPrivate->pTimezone);
    self->pPrivate->pLocations = locationsSettingsNew (self->pPrivate->pSettings);

    GDateTime *pNow = clockGetLocaltime (self->pPrivate->pClock);
    self->pPrivate->pCalendarMonth = g_date_time_ref (pNow);

    if (!self->pPrivate->bGreeter)
    {
        self->pPrivate->pEngine = edsEngine_new ();
    }

    self->pPrivate->pCalendarPlanner = createPlanner (self);
    self->pPrivate->pUpcomingPlanner = createPlanner (self);
    setCalendarMonthRange (self, pNow);
    setUpcomingRange (self, pNow);
    g_date_time_unref (pNow);

    ActionsCallbacks cActionCallbacks = {0};
    cActionCallbacks.getLocalTime = getLocaltime;
    cActionCallbacks.getCalendarMonth = getCalendarMonth;
    cActionCallbacks.getCalendarAppointments = getCalendarAppointments;
    cActionCallbacks.getUpcomingAppointments = getUpcomingAppointments;
    cActionCallbacks.setCalendarDate = setCalendarDate;
    cActionCallbacks.openAppointment = openAppointment;
    cActionCallbacks.openCalendarApp = openCalendarApp;
    cActionCallbacks.openSettingsApp = openSettingsApp;
    cActionCallbacks.setLocation = setLocation;

    self->pPrivate->pActions = actions_new (self->pPrivate->pSettings, &cActionCallbacks, self, NULL);
    g_signal_connect_object (self->pPrivate->pCalendarPlanner, "appointments-changed", G_CALLBACK (onMonthAppointmentsChanged), self->pPrivate->pActions, 0);

    self->pPrivate->pFormatter = formatter_new (self->pPrivate->pClock, self->pPrivate->pSettings);

    DatetimeMenuCallbacks cMenuCallbacks = {0};
    cMenuCallbacks.get_now = getLocaltime;
    cMenuCallbacks.getCalendarMonth = getCalendarMonth;
    cMenuCallbacks.getUpcomingAppointments = getUpcomingAppointments;
    cMenuCallbacks.get_locations = menuGetLocations;
    cMenuCallbacks.has_calendar_app = menuHasCalendarApp;

    self->pPrivate->pMenu = datetime_menu_new (self->pPrivate->bGreeter, self->pPrivate->pFormatter, &cMenuCallbacks, self, NULL);

    g_signal_connect_object (self->pPrivate->pUpcomingPlanner, "appointments-changed", G_CALLBACK (onMenuUpcomingChanged), self->pPrivate->pMenu, 0);
    g_signal_connect_object (self->pPrivate->pClock, "date-changed", G_CALLBACK (onMenuClockDateChanged), self->pPrivate->pMenu, 0);
    g_signal_connect_object (self->pPrivate->pClock, "minute-changed", G_CALLBACK (onMenuClockMinuteChanged), self->pPrivate->pMenu, 0);
    g_signal_connect_object (self->pPrivate->pLocations, "notify::items", G_CALLBACK (onMenuLocationsChanged), self->pPrivate->pMenu, 0);
    g_signal_connect_object (self->pPrivate->pFormatter, "notify::header", G_CALLBACK (onHeaderChanged), self, 0);

    self->pPrivate->pIndicator = app_indicator_new ("ayatana-appindicator-datetime", "ayatana-appindicator-datetime", APP_INDICATOR_CATEGORY_SYSTEM_SERVICES);
    app_indicator_set_menu (self->pPrivate->pIndicator, G_MENU (datetime_menu_get_model (self->pPrivate->pMenu)));
    GActionGroup *pActionGroup = actionsGetActionGroup (self->pPrivate->pActions);
    app_indicator_set_actions (self->pPrivate->pIndicator, G_SIMPLE_ACTION_GROUP (pActionGroup));
    app_indicator_set_tooltip (self->pPrivate->pIndicator, NULL, NULL, _("Time and date settings, quick calendar access"));
    app_indicator_set_title (self->pPrivate->pIndicator, _("Date and Time"));
    app_indicator_set_icon (self->pPrivate->pIndicator, "ayatana-appindicator-datetime", _("Date and time"));
    updateLabel (self);
    app_indicator_set_status (self->pPrivate->pIndicator, APP_INDICATOR_STATUS_ACTIVE);
    app_indicator_set_ordering_index (self->pPrivate->pIndicator, 20);
    app_indicator_set_icon_visible (self->pPrivate->pIndicator, FALSE);
    g_object_unref (pSystemBus);

    return self;
}
