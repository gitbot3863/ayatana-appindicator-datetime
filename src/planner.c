#include "planner.h"

#include "appointment.h"

struct _DatetimeRangePlanner
{
    GObject cParent;
    DatetimeTimezone *pTimezone;
    gpointer pEngine;
    GDestroyNotify pEngineDestroy;
    DatetimePlannerFetchFunc pFetchFunc;
    GDateTime *pBegin;
    GDateTime *pEnd;
    GPtrArray *lAppointments;
    guint nRebuildTag;
    guint64 nRequestSerial;
    gulong nTimezoneNotifyId;
};

typedef struct
{
    DatetimeRangePlanner *pPlanner;
    guint64 nRequestSerial;
}
AppointmentRequest;

enum
{
    APPOINTMENTS_CHANGED,
    LAST_SIGNAL
};

static guint m_lSignals[LAST_SIGNAL] = { 0 };

G_DEFINE_TYPE (DatetimeRangePlanner, datetime_range_planner, G_TYPE_OBJECT)

static void datetimeRangePlannerOnAppointmentsReady (GPtrArray *lAppointments, gpointer pUserData)
{
    AppointmentRequest *pRequest = pUserData;
    DatetimeRangePlanner *pPlanner = pRequest->pPlanner;

    if (pRequest->nRequestSerial == pPlanner->nRequestSerial)
    {
        g_clear_pointer (&pPlanner->lAppointments, g_ptr_array_unref);

        if (lAppointments == NULL)
            lAppointments = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);

        pPlanner->lAppointments = lAppointments;
        g_signal_emit (pPlanner, m_lSignals[APPOINTMENTS_CHANGED], 0);
    }
    else
    {
        g_clear_pointer (&lAppointments, g_ptr_array_unref);
    }

    g_object_unref (pPlanner);
    g_free (pRequest);
}

static gboolean datetimeRangePlannerRebuildNow (gpointer pUserData)
{
    DatetimeRangePlanner *pPlanner = DATETIME_RANGE_PLANNER (pUserData);
    pPlanner->nRebuildTag = 0;

    if (pPlanner->pBegin == NULL || pPlanner->pEnd == NULL || pPlanner->pFetchFunc == NULL)
        return G_SOURCE_REMOVE;

    AppointmentRequest *pRequest = g_new0 (AppointmentRequest, 1);
    pRequest->pPlanner = g_object_ref (pPlanner);
    pRequest->nRequestSerial = pPlanner->nRequestSerial;

    pPlanner->pFetchFunc (pPlanner->pEngine,
                          pPlanner->pBegin,
                          pPlanner->pEnd,
                          datetimeRangePlannerOnAppointmentsReady,
                          pRequest);

    return G_SOURCE_REMOVE;
}

static void datetimeRangePlannerOnTimezoneChanged (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    DatetimeRangePlanner *pPlanner = DATETIME_RANGE_PLANNER (pUserData);
    datetime_range_planner_schedule_rebuild (pPlanner);
}

static void datetime_range_planner_dispose (GObject *pObject)
{
    DatetimeRangePlanner *pPlanner = DATETIME_RANGE_PLANNER (pObject);

    if (pPlanner->pTimezone != NULL && pPlanner->nTimezoneNotifyId != 0)
    {
        g_signal_handler_disconnect (pPlanner->pTimezone, pPlanner->nTimezoneNotifyId);
        pPlanner->nTimezoneNotifyId = 0;
    }

    g_clear_object (&pPlanner->pTimezone);

    G_OBJECT_CLASS (datetime_range_planner_parent_class)->dispose (pObject);
}

static void datetime_range_planner_finalize (GObject *pObject)
{
    DatetimeRangePlanner *pPlanner = DATETIME_RANGE_PLANNER (pObject);

    if (pPlanner->nRebuildTag != 0)
        g_source_remove (pPlanner->nRebuildTag);

    g_clear_pointer (&pPlanner->pBegin, g_date_time_unref);
    g_clear_pointer (&pPlanner->pEnd, g_date_time_unref);
    g_clear_pointer (&pPlanner->lAppointments, g_ptr_array_unref);

    if (pPlanner->pEngineDestroy != NULL && pPlanner->pEngine != NULL)
        pPlanner->pEngineDestroy (pPlanner->pEngine);

    G_OBJECT_CLASS (datetime_range_planner_parent_class)->finalize (pObject);
}

static void datetime_range_planner_class_init (DatetimeRangePlannerClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->dispose = datetime_range_planner_dispose;
    pObjectClass->finalize = datetime_range_planner_finalize;

    m_lSignals[APPOINTMENTS_CHANGED] = g_signal_new ("appointments-changed",
                                                      G_TYPE_FROM_CLASS (pClass),
                                                      G_SIGNAL_RUN_LAST,
                                                      0,
                                                      NULL,
                                                      NULL,
                                                      NULL,
                                                      G_TYPE_NONE,
                                                      0);
}

static void datetime_range_planner_init (DatetimeRangePlanner *pPlanner)
{
    pPlanner->lAppointments = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);
}

DatetimeRangePlanner* datetime_range_planner_new (DatetimeTimezone *pTimezone, DatetimePlannerFetchFunc pFetchFunc, gpointer pEngine, GDestroyNotify pEngineDestroy)
{
    g_return_val_if_fail (DATETIME_IS_TIMEZONE (pTimezone), NULL);
    g_return_val_if_fail (pFetchFunc != NULL, NULL);

    DatetimeRangePlanner *pPlanner = g_object_new (DATETIME_TYPE_RANGE_PLANNER, NULL);
    pPlanner->pTimezone = g_object_ref (pTimezone);
    pPlanner->pEngine = pEngine;
    pPlanner->pEngineDestroy = pEngineDestroy;
    pPlanner->pFetchFunc = pFetchFunc;
    pPlanner->nTimezoneNotifyId = g_signal_connect (pTimezone,
                                                     "notify::timezone",
                                                     G_CALLBACK (datetimeRangePlannerOnTimezoneChanged),
                                                     pPlanner);

    return pPlanner;
}

void datetime_range_planner_set_range (DatetimeRangePlanner *pPlanner, GDateTime *pBegin, GDateTime *pEnd)
{
    g_return_if_fail (DATETIME_IS_RANGE_PLANNER (pPlanner));
    g_return_if_fail (pBegin != NULL);
    g_return_if_fail (pEnd != NULL);

    gint nBeginComparison = pPlanner->pBegin != NULL ? g_date_time_compare (pPlanner->pBegin, pBegin) : 1;
    gint nEndComparison = pPlanner->pEnd != NULL ? g_date_time_compare (pPlanner->pEnd, pEnd) : 1;
    gboolean bChanged = nBeginComparison != 0 || nEndComparison != 0;

    if (bChanged)
    {
        g_clear_pointer (&pPlanner->pBegin, g_date_time_unref);
        g_clear_pointer (&pPlanner->pEnd, g_date_time_unref);
        pPlanner->pBegin = g_date_time_ref (pBegin);
        pPlanner->pEnd = g_date_time_ref (pEnd);
        datetime_range_planner_schedule_rebuild (pPlanner);
    }
}

void datetime_range_planner_schedule_rebuild (DatetimeRangePlanner *pPlanner)
{
    static const guint nArbitraryBatchMsec = 200;

    g_return_if_fail (DATETIME_IS_RANGE_PLANNER (pPlanner));

    pPlanner->nRequestSerial++;

    if (pPlanner->nRebuildTag == 0)
        pPlanner->nRebuildTag = g_timeout_add (nArbitraryBatchMsec, datetimeRangePlannerRebuildNow, pPlanner);
}

const GPtrArray* datetime_range_planner_get_appointments (DatetimeRangePlanner *pPlanner)
{
    g_return_val_if_fail (DATETIME_IS_RANGE_PLANNER (pPlanner), NULL);

    return pPlanner->lAppointments;
}
