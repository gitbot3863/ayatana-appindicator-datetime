#include "engine-eds.h"

#include "date-time.h"
#include "utils.h"

#include <libaccounts-glib.h>
#include <libaccounts-glib/ag-account.h>
#include <libecal/libecal.h>
#include <libedataserver/libedataserver.h>
#include <libical/ical.h>
#include <libical/icaltime.h>

#include <string.h>
#include <time.h>

typedef struct
{
    AgManager *pAccountsManager;
    GCancellable *pCancellable;
    ESourceRegistry *pSourceRegistry;
    GHashTable *dSources;
    GHashTable *dClients;
    GHashTable *dViews;
    GHashTable *dMyEmails;
    guint nRebuildTag;
    time_t tRebuildDeadline;
    gboolean bShutdown;
}
DatetimeEdsEnginePrivate;

struct _DatetimeEdsEngine
{
    GObject cParent;
    DatetimeEdsEnginePrivate *pPrivate;
};

enum
{
    SIGNAL_CHANGED,
    N_SIGNALS
};

static guint g_nSignals[N_SIGNALS];

G_DEFINE_TYPE_WITH_PRIVATE (DatetimeEdsEngine, datetime_eds_engine, G_TYPE_OBJECT)

static DatetimeEdsEnginePrivate* datetimeEdsEngineGetPrivate (DatetimeEdsEngine *pEngine)
{
    return pEngine->pPrivate;
}

typedef struct
{
    gint nRefCount;
    DatetimeEdsEngine *pEngine;
    ICalTimezone *pDefaultTimezone;
    GTimeZone *pTimezone;
    GDateTime *pBegin;
    GDateTime *pEnd;
    GPtrArray *lAppointments;
    DatetimeEngineAppointmentsReadyFunc pCallback;
    gpointer pUserData;
}
AppointmentTask;

typedef struct
{
    AppointmentTask *pTask;
    ECalClient *pClient;
    GCancellable *pCancellable;
    gchar *sColor;
    GList *lComponents;
    GList *lInstanceComponents;
    GPtrArray *lParentUids;
    GHashTable *dParentUids;
    guint nParentUidIndex;
}
ClientSubtask;

typedef struct
{
    GDateTime *pBegin;
    GDateTime *pEnd;
}
AppointmentInterval;

static void appointmentIntervalFree (AppointmentInterval *pInterval)
{
    if (pInterval == NULL)
        return;

    g_clear_pointer (&pInterval->pBegin, g_date_time_unref);
    g_clear_pointer (&pInterval->pEnd, g_date_time_unref);
    g_free (pInterval);
}


static gint appointmentCompare (gconstpointer pFirstData, gconstpointer pSecondData)
{
    const Appointment *pFirst = *(Appointment * const *) pFirstData;
    const Appointment *pSecond = *(Appointment * const *) pSecondData;

    if (pFirst->pBegin == NULL)
        return pSecond->pBegin == NULL ? 0 : -1;

    if (pSecond->pBegin == NULL)
        return 1;

    return datetime_compare (pFirst->pBegin, pSecond->pBegin);
}

static void appointmentTaskUnref (AppointmentTask *pTask)
{
    if (!g_atomic_int_dec_and_test (&pTask->nRefCount))
        return;

    g_ptr_array_sort (pTask->lAppointments, appointmentCompare);

    if (pTask->pCallback != NULL)
    {
        GPtrArray *lAppointments = pTask->lAppointments;
        pTask->lAppointments = NULL;
        pTask->pCallback (lAppointments, pTask->pUserData);
    }

    g_clear_pointer (&pTask->lAppointments, g_ptr_array_unref);
    g_clear_pointer (&pTask->pBegin, g_date_time_unref);
    g_clear_pointer (&pTask->pEnd, g_date_time_unref);
    g_clear_pointer (&pTask->pTimezone, g_time_zone_unref);
    g_clear_object (&pTask->pEngine);
    g_free (pTask);
}

static gboolean datetimeEdsEngineSetDirtyNowStatic (gpointer pUserData)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pUserData);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    pPrivate->nRebuildTag = 0;
    pPrivate->tRebuildDeadline = 0;
    if (!pPrivate->bShutdown)
        g_signal_emit (pEngine, g_nSignals[SIGNAL_CHANGED], 0);

    return G_SOURCE_REMOVE;
}

static void datetimeEdsEngineSetDirtySoon (DatetimeEdsEngine *pEngine)
{
    static const guint nMinBatchSec = 1;
    static const guint nMaxBatchSec = 60;
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    time_t tNow;

    if (pPrivate->bShutdown)
        return;

    tNow = time (NULL);

    if (pPrivate->tRebuildDeadline == 0)
    {
        pPrivate->tRebuildDeadline = tNow + nMaxBatchSec;
        pPrivate->nRebuildTag = g_timeout_add_seconds (nMinBatchSec,
                                                       datetimeEdsEngineSetDirtyNowStatic,
                                                       pEngine);
    }
    else if (tNow < pPrivate->tRebuildDeadline)
    {
        if (pPrivate->nRebuildTag != 0)
            g_source_remove (pPrivate->nRebuildTag);
        pPrivate->nRebuildTag = g_timeout_add_seconds (nMinBatchSec,
                                                       datetimeEdsEngineSetDirtyNowStatic,
                                                       pEngine);
    }
}

static GTimeZone* datetimeEdsEngineTimezoneFromName (const gchar *tzid, ECalClient *pClient, GCancellable *pCancellable, ICalTimezone **pIcalTimezone)
{
    ICalTimezone *pICalTimezone = NULL;
    const gchar *sIdentifier = NULL;

    if (tzid == NULL)
        return NULL;

    pICalTimezone = i_cal_timezone_get_builtin_timezone_from_tzid (tzid);

    if (pICalTimezone == NULL)
        pICalTimezone = i_cal_timezone_get_builtin_timezone (tzid);

    if (pClient != NULL && pICalTimezone == NULL)
        e_cal_client_get_timezone_sync (pClient, tzid, &pICalTimezone, pCancellable, NULL);

    if (pIcalTimezone != NULL)
        *pIcalTimezone = pICalTimezone;

    if (pICalTimezone != NULL)
    {
        sIdentifier = i_cal_timezone_get_display_name (pICalTimezone);

        if (sIdentifier == NULL)
            sIdentifier = i_cal_timezone_get_location (pICalTimezone);
    }

    if (sIdentifier != NULL)
    {
        const gchar *sMatch;
        const gchar *sKey = "/freeassociation.sourceforge.net/";

        sMatch = strstr (sIdentifier, sKey);

        if (sMatch != NULL)
        {
            sIdentifier = sMatch + strlen (sKey);
            sKey = "Tzfile/";
            sMatch = strstr (sIdentifier, sKey);

            if (sMatch != NULL)
                sIdentifier = sMatch + strlen (sKey);
        }
    }

    if (sIdentifier == NULL)
    {
        g_warning ("Unrecognized TZID: '%s'", tzid);

        return NULL;
    }

    GTimeZone *pTimezone = g_time_zone_new_identifier (sIdentifier);

    if (pTimezone == NULL)
        pTimezone = g_time_zone_new_utc ();

    return pTimezone;
}

static GDateTime* datetimeEdsEngineDatetimeFromComponentDateTime (ECalClient *pClient, GCancellable *pCancellable, const ECalComponentDateTime *component_datetime, GTimeZone *pDefaultTimezone)
{
    ICalTime *pValue;
    ICalTimezone *pICalTimezone;
    GTimeZone *pTimezone;
    GDateTime *pDateTime;

    if (component_datetime == NULL)
        return NULL;

    pValue = e_cal_component_datetime_get_value (component_datetime);

    if (pValue == NULL)
        return NULL;

    pICalTimezone = i_cal_time_get_timezone (pValue);
    pTimezone = datetimeEdsEngineTimezoneFromName (pICalTimezone != NULL ? i_cal_timezone_get_tzid (pICalTimezone) : NULL,
                                                        pClient,
                                                        pCancellable,
                                                        NULL);

    if (pTimezone == NULL)
        pTimezone = g_time_zone_ref (pDefaultTimezone);

    pDateTime = datetime_new (pTimezone,
                              i_cal_time_get_year (pValue),
                              i_cal_time_get_month (pValue),
                              i_cal_time_get_day (pValue),
                              i_cal_time_get_hour (pValue),
                              i_cal_time_get_minute (pValue),
                              i_cal_time_get_second (pValue));
    g_time_zone_unref (pTimezone);

    return pDateTime;
}

static gboolean datetimeEdsEngineEnsureAlarmHasTrigger (ECalComponentAlarm *pAlarm, ECalComponentAlarm **pReplacement)
{
    ECalComponentAlarmTrigger *pTrigger;

    *pReplacement = NULL;
    pTrigger = e_cal_component_alarm_get_trigger (pAlarm);

    if (pTrigger == NULL || e_cal_component_alarm_trigger_get_kind (pTrigger) == E_CAL_COMPONENT_ALARM_TRIGGER_NONE)
    {
        ECalComponentAlarm *pCopy = e_cal_component_alarm_copy (pAlarm);
        ICalDuration *pDuration = i_cal_duration_new_null_duration ();
        ECalComponentAlarmTrigger *pNewTrigger = e_cal_component_alarm_trigger_new_relative (E_CAL_COMPONENT_ALARM_TRIGGER_RELATIVE_START,
                                                                                             pDuration);
        e_cal_component_alarm_trigger_set_duration (pNewTrigger, pDuration);
        e_cal_component_alarm_set_trigger (pCopy, pNewTrigger);
        *pReplacement = pCopy;
        e_cal_component_alarm_trigger_free (pNewTrigger);
        g_clear_object (&pDuration);
    }

    return *pReplacement != NULL;
}

static gboolean datetimeEdsEngineOnEventGenerated (ICalComponent *pIcalComponent, ICalTime *pStart G_GNUC_UNUSED, ICalTime *pEnd G_GNUC_UNUSED, gpointer pUserData, GCancellable *pCancellable G_GNUC_UNUSED, GError **pError G_GNUC_UNUSED)
{
    ClientSubtask *pSubtask = pUserData;
    const gchar *sUid;
    ECalComponent *pComponent;
    GSList *lAlarmUids;
    sUid = i_cal_component_get_uid (pIcalComponent);
    pComponent = e_cal_component_new_from_icalcomponent (i_cal_component_clone (pIcalComponent));
    lAlarmUids = e_cal_component_get_alarm_uids (pComponent);

    for (GSList *lAlarm = lAlarmUids; lAlarm != NULL; lAlarm = lAlarm->next)
    {
        const gchar *sAlarmUid = lAlarm->data;
        ECalComponentAlarm *pAlarm = e_cal_component_get_alarm (pComponent, sAlarmUid);

        if (pAlarm != NULL)
        {
            ECalComponentAlarm *pReplacement = NULL;

            if (datetimeEdsEngineEnsureAlarmHasTrigger (pAlarm, &pReplacement))
            {
                e_cal_component_remove_alarm (pComponent, sAlarmUid);
                e_cal_component_add_alarm (pComponent, pReplacement);
                e_cal_component_alarm_free (pReplacement);
            }

            e_cal_component_alarm_free (pAlarm);
        }
    }

    g_slist_free_full (lAlarmUids, g_free);

    if (e_cal_component_is_instance (pComponent) && sUid != NULL)
    {
        if (!g_hash_table_contains (pSubtask->dParentUids, sUid))
        {
            g_hash_table_add (pSubtask->dParentUids, g_strdup (sUid));
            g_ptr_array_add (pSubtask->lParentUids, g_strdup (sUid));
        }

        pSubtask->lInstanceComponents = g_list_append (pSubtask->lInstanceComponents, pComponent);
    }
    else
    {
        pSubtask->lComponents = g_list_append (pSubtask->lComponents, pComponent);
    }

    return TRUE;
}









static void datetimeEdsEngineAddEventFetchListDone (ClientSubtask *pSubtask);

static void datetimeEdsEngineFetchDetachedInstances (GObject *pSource G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
{
    ClientSubtask *pSubtask = pUserData;

    if (pResult != NULL)
    {
        GError *pError = NULL;
        GSList *lComponents = NULL;

        e_cal_client_get_objects_for_uid_finish (pSubtask->pClient, pResult, &lComponents, &pError);

        if (pError != NULL)
        {
            g_warning ("Fail to retrieve detached instances: %s", pError->message);
            g_clear_error (&pError);
        }
        else
        {
            for (GSList *lInstance = lComponents; lInstance != NULL; lInstance = lInstance->next)
            {
                ECalComponent *pInstance = E_CAL_COMPONENT (lInstance->data);
                ECalComponentId *pInstanceId = e_cal_component_get_id (pInstance);

                for (GList *lComponent = pSubtask->lInstanceComponents; lComponent != NULL; lComponent = lComponent->next)
                {
                    ECalComponent *pComponent = E_CAL_COMPONENT (lComponent->data);
                    ECalComponentId *pComponentId = e_cal_component_get_id (pComponent);

                    if (e_cal_component_id_equal (pInstanceId, pComponentId))
                    {
                        g_object_unref (pComponent);
                        lComponent->data = g_object_ref (pInstance);
                        e_cal_component_id_free (pComponentId);
                        break;
                    }

                    e_cal_component_id_free (pComponentId);
                }

                e_cal_component_id_free (pInstanceId);
            }

            e_client_util_free_object_slist (lComponents);
        }
    }

    if (pSubtask->nParentUidIndex >= pSubtask->lParentUids->len)
    {
        datetimeEdsEngineAddEventFetchListDone (pSubtask);
        return;
    }

    const gchar *sUid = g_ptr_array_index (pSubtask->lParentUids, pSubtask->nParentUidIndex);
    pSubtask->nParentUidIndex++;

    e_cal_client_get_objects_for_uid (pSubtask->pClient,
                                      sUid,
                                      pSubtask->pCancellable,
                                      datetimeEdsEngineFetchDetachedInstances,
                                      pSubtask);
}

static void datetimeEdsEngineOnEventGeneratedListReady (gpointer pUserData)
{
    datetimeEdsEngineFetchDetachedInstances (NULL, NULL, pUserData);
}

static gint datetimeEdsEngineSortEventsByStartDate (gconstpointer pFirstData, gconstpointer pSecondData)
{
    ECalComponent *pFirst = E_CAL_COMPONENT (pFirstData);
    ECalComponent *pSecond = E_CAL_COMPONENT (pSecondData);
    ECalComponentDateTime *pFirstDateTime = e_cal_component_get_dtstart (pFirst);
    ECalComponentDateTime *pSecondDateTime = e_cal_component_get_dtstart (pSecond);
    ICalTime *pFirstValue = pFirstDateTime != NULL ? e_cal_component_datetime_get_value (pFirstDateTime) : NULL;
    ICalTime *pSecondValue = pSecondDateTime != NULL ? e_cal_component_datetime_get_value (pSecondDateTime) : NULL;
    time_t tFirst = pFirstValue != NULL ? i_cal_time_as_timet (pFirstValue) : 0;
    time_t tSecond = pSecondValue != NULL ? i_cal_time_as_timet (pSecondValue) : 0;
    gint nResult = tFirst < tSecond ? -1 : (tFirst > tSecond ? 1 : 0);

    g_clear_pointer (&pFirstDateTime, e_cal_component_datetime_free);
    g_clear_pointer (&pSecondDateTime, e_cal_component_datetime_free);

    return nResult;
}

static gboolean datetimeEdsEngineIsAlarmInteresting (ECalComponentAlarm *pAlarm)
{
    if (pAlarm == NULL)
        return FALSE;

    ECalComponentAlarmAction eAction = e_cal_component_alarm_get_action (pAlarm);

    return eAction == E_CAL_COMPONENT_ALARM_AUDIO || eAction == E_CAL_COMPONENT_ALARM_DISPLAY;
}

static gboolean datetimeEdsEngineEventHasValidAlarms (ECalComponent *pComponent)
{
    GSList *lUids;
    gboolean bValid = FALSE;

    if (!e_cal_component_has_alarms (pComponent))
        return FALSE;

    lUids = e_cal_component_get_alarm_uids (pComponent);

    for (GSList *lUid = lUids; lUid != NULL; lUid = lUid->next)
    {
        ECalComponentAlarm *pAlarm = e_cal_component_get_alarm (pComponent, lUid->data);
        bValid = datetimeEdsEngineIsAlarmInteresting (pAlarm);
        g_clear_pointer (&pAlarm, e_cal_component_alarm_free);

        if (bValid)
            break;
    }

    g_slist_free_full (lUids, g_free);

    return bValid;
}

static gboolean datetimeEdsEngineIsComponentInteresting (DatetimeEdsEngine *pEngine, ECalComponent *pComponent)
{
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    ECalComponentVType eType = e_cal_component_get_vtype (pComponent);
    ICalPropertyStatus eStatus;
    GSList *lAttendees;
    gboolean bDeclined = FALSE;

    if (eType != E_CAL_COMPONENT_EVENT && eType != E_CAL_COMPONENT_TODO)
        return FALSE;

    eStatus = e_cal_component_get_status (pComponent);

    if (eStatus == I_CAL_STATUS_COMPLETED || eStatus == I_CAL_STATUS_CANCELLED)
        return FALSE;

    lAttendees = e_cal_component_get_attendees (pComponent);

    for (GSList *lAttendee = lAttendees; lAttendee != NULL; lAttendee = lAttendee->next)
    {
        ECalComponentAttendee *pAttendee = lAttendee->data;
        const gchar *sValue = e_cal_component_attendee_get_value (pAttendee);

        if (sValue != NULL && g_str_has_prefix (sValue, "mailto:") &&
            g_hash_table_contains (pPrivate->dMyEmails, sValue + 7))
        {
            bDeclined = e_cal_component_attendee_get_partstat (pAttendee) == I_CAL_PARTSTAT_DECLINED;

            break;
        }
    }

    g_slist_free_full (lAttendees, (GDestroyNotify) e_cal_component_attendee_free);

    return !bDeclined;
}

static GDateTime* datetimeEdsEngineGetComponentDatetime (ECalClient *pClient, GCancellable *pCancellable, ECalComponent *pComponent, gboolean bStart, GTimeZone *pTimezone)
{
    ECalComponentDateTime *pComponentDateTime = bStart
        ? e_cal_component_get_dtstart (pComponent)
        : e_cal_component_get_dtend (pComponent);
    GDateTime *pDateTime = NULL;

    if (pComponentDateTime != NULL)
    {
        ICalTime *pValue = e_cal_component_datetime_get_value (pComponentDateTime);

        if (pValue != NULL)
            pDateTime = datetimeEdsEngineDatetimeFromComponentDateTime (pClient,
                                                                                pCancellable,
                                                                                pComponentDateTime,
                                                                                pTimezone);

        else if (!bStart)
            pDateTime = NULL;

        e_cal_component_datetime_free (pComponentDateTime);
    }

    return pDateTime;
}

static Appointment* datetimeEdsEngineGetAppointment (ECalClient *pClient, GCancellable *pCancellable, ECalComponent *pComponent, GTimeZone *pTimezone)
{
    const gchar *sUid = e_cal_component_get_uid (pComponent);
    ECalComponentText *pSummary = e_cal_component_get_summary (pComponent);
    const gchar *sSummary = pSummary != NULL ? e_cal_component_text_get_value (pSummary) : NULL;
    GDateTime *pBegin = datetimeEdsEngineGetComponentDatetime (pClient, pCancellable, pComponent, TRUE, pTimezone);
    GDateTime *pEnd = datetimeEdsEngineGetComponentDatetime (pClient, pCancellable, pComponent, FALSE, pTimezone);

    if (pEnd == NULL && pBegin != NULL)
        pEnd = g_date_time_ref (pBegin);

    Appointment *pAppointment = appointmentNew (sUid, NULL, sSummary, pBegin, pEnd);
    gchar *sBegin = pBegin != NULL ? datetime_format (pBegin, "%F %T %z") : g_strdup ("");
    gchar *sEnd = pEnd != NULL ? datetime_format (pEnd, "%F %T %z") : g_strdup ("");
    ICalComponent *pICalComponent = e_cal_component_get_icalcomponent (pComponent);

    g_debug ("%s got appointment from %s to %s: %s",
             G_STRLOC,
             sBegin,
             sEnd,
             i_cal_component_as_ical_string (pICalComponent));

    g_free (sBegin);
    g_free (sEnd);
    g_clear_pointer (&pSummary, e_cal_component_text_free);
    g_clear_pointer (&pBegin, g_date_time_unref);
    g_clear_pointer (&pEnd, g_date_time_unref);

    return pAppointment;
}

static gint appointmentIntervalCompare (gconstpointer pFirstData, gconstpointer pSecondData)
{
    const AppointmentInterval *pFirst = *(AppointmentInterval * const *) pFirstData;
    const AppointmentInterval *pSecond = *(AppointmentInterval * const *) pSecondData;
    gint nComparison = datetime_compare (pFirst->pBegin, pSecond->pBegin);

    if (nComparison == 0)
        nComparison = datetime_compare (pFirst->pEnd, pSecond->pEnd);

    return nComparison;
}

static void datetimeEdsEngineAddEventInstancesToSubtask (ECalComponentAlarms *component_alarms, ClientSubtask *pSubtask, GTimeZone *pTimezone)
{
    ECalComponent *pComponent = e_cal_component_alarms_get_component (component_alarms);
    Appointment *pBaseline;
    GPtrArray *lInstances;
    GSList *lAlarmInstances;

    if (!datetimeEdsEngineIsComponentInteresting (pSubtask->pTask->pEngine, pComponent))
        return;

    pBaseline = datetimeEdsEngineGetAppointment (pSubtask->pClient,
                                                     pSubtask->pCancellable,
                                                     pComponent,
                                                     pTimezone);
    g_free (pBaseline->sColor);
    pBaseline->sColor = g_strdup (pSubtask->sColor);
    lInstances = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentIntervalFree);
    lAlarmInstances = e_cal_component_alarms_get_instances (component_alarms);

    for (GSList *lInstance = lAlarmInstances; lInstance != NULL; lInstance = lInstance->next)
    {
        ECalComponentAlarmInstance *pAlarmInstance = lInstance->data;
        ECalComponentAlarm *pAlarm = e_cal_component_get_alarm (pComponent,
                                                                 e_cal_component_alarm_instance_get_uid (pAlarmInstance));

        if (datetimeEdsEngineIsAlarmInteresting (pAlarm))
        {
            AppointmentInterval *pInterval = g_new0 (AppointmentInterval, 1);
            gint64 tBegin = e_cal_component_alarm_instance_get_occur_start (pAlarmInstance);
            gint64 tEnd = e_cal_component_alarm_instance_get_occur_end (pAlarmInstance);
            gboolean bDuplicate = FALSE;

            pInterval->pBegin = datetime_new_from_unix (pTimezone, tBegin);
            pInterval->pEnd = datetime_new_from_unix (pTimezone, tEnd);

            for (guint nIndex = 0; nIndex < lInstances->len; nIndex++)
            {
                AppointmentInterval *pExisting = g_ptr_array_index (lInstances, nIndex);

                if (datetime_compare (pInterval->pBegin, pExisting->pBegin) == 0 &&
                    datetime_compare (pInterval->pEnd, pExisting->pEnd) == 0)
                {
                    bDuplicate = TRUE;

                    break;
                }
            }

            if (bDuplicate)
            {
                g_clear_pointer (&pInterval->pBegin, g_date_time_unref);
                g_clear_pointer (&pInterval->pEnd, g_date_time_unref);
                g_free (pInterval);
            }
            else
            {
                /* The free function below owns both date-time references. */
                g_ptr_array_add (lInstances, pInterval);
            }
        }

        g_clear_pointer (&pAlarm, e_cal_component_alarm_free);
    }

    g_ptr_array_sort (lInstances, appointmentIntervalCompare);

    for (guint nIndex = 0; nIndex < lInstances->len; nIndex++)
    {
        AppointmentInterval *pInterval = g_ptr_array_index (lInstances, nIndex);
        Appointment *pAppointment = appointmentCopy (pBaseline);

        g_clear_pointer (&pAppointment->pBegin, g_date_time_unref);
        g_clear_pointer (&pAppointment->pEnd, g_date_time_unref);
        pAppointment->pBegin = g_date_time_ref (pInterval->pBegin);
        pAppointment->pEnd = g_date_time_ref (pInterval->pEnd);
        g_ptr_array_add (pSubtask->pTask->lAppointments, pAppointment);
    }

    g_ptr_array_unref (lInstances);
    appointmentFree (pBaseline);
}





static void datetimeEdsEngineAddEventFetchListDone (ClientSubtask *pSubtask)
{
    static const ECalComponentAlarmAction eOmit[] = { (ECalComponentAlarmAction) -1 };
    GSList *lComponentAlarms = NULL;

    e_cal_util_generate_alarms_for_list (pSubtask->lInstanceComponents,
                                         datetime_to_unix (pSubtask->pTask->pBegin),
                                         datetime_to_unix (pSubtask->pTask->pEnd),
                                         (ECalComponentAlarmAction *) eOmit,
                                         &lComponentAlarms,
                                         e_cal_client_tzlookup_cb,
                                         pSubtask->pClient,
                                         NULL);

    e_cal_util_generate_alarms_for_list (pSubtask->lComponents,
                                         datetime_to_unix (pSubtask->pTask->pBegin),
                                         datetime_to_unix (pSubtask->pTask->pEnd),
                                         (ECalComponentAlarmAction *) eOmit,
                                         &lComponentAlarms,
                                         e_cal_client_tzlookup_cb,
                                         pSubtask->pClient,
                                         pSubtask->pTask->pDefaultTimezone);

    for (GSList *lAlarm = lComponentAlarms; lAlarm != NULL; lAlarm = lAlarm->next)
        datetimeEdsEngineAddEventInstancesToSubtask (lAlarm->data, pSubtask, pSubtask->pTask->pTimezone);

    pSubtask->lComponents = g_list_concat (pSubtask->lComponents, pSubtask->lInstanceComponents);
    pSubtask->lInstanceComponents = NULL;
    pSubtask->lComponents = g_list_sort (pSubtask->lComponents,
                                        datetimeEdsEngineSortEventsByStartDate);

    for (GList *lComponent = pSubtask->lComponents; lComponent != NULL; lComponent = lComponent->next)
    {
        ECalComponent *pComponent = E_CAL_COMPONENT (lComponent->data);

        if (!datetimeEdsEngineEventHasValidAlarms (pComponent) &&
            datetimeEdsEngineIsComponentInteresting (pSubtask->pTask->pEngine, pComponent))
        {
            Appointment *pAppointment = datetimeEdsEngineGetAppointment (pSubtask->pClient,
                                                                                   pSubtask->pCancellable,
                                                                                   pComponent,
                                                                                   pSubtask->pTask->pTimezone);
            g_free (pAppointment->sColor);
            pAppointment->sColor = g_strdup (pSubtask->sColor);
            g_ptr_array_add (pSubtask->pTask->lAppointments, pAppointment);
        }
    }

    g_slist_free_full (lComponentAlarms, (GDestroyNotify) e_cal_component_alarms_free);

    g_list_free_full (pSubtask->lComponents, g_object_unref);
    g_list_free_full (pSubtask->lInstanceComponents, g_object_unref);
    g_clear_pointer (&pSubtask->lParentUids, g_ptr_array_unref);
    g_clear_pointer (&pSubtask->dParentUids, g_hash_table_unref);
    g_clear_object (&pSubtask->pClient);
    g_clear_object (&pSubtask->pCancellable);
    g_clear_pointer (&pSubtask->sColor, g_free);
    appointmentTaskUnref (pSubtask->pTask);
    g_free (pSubtask);
}

static void datetimeEdsEngineReloadMyEmails (DatetimeEdsEngine *pEngine)
{
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    GHashTable *dEmails = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    GList *lAccountIds = ag_manager_list (pPrivate->pAccountsManager);
    gboolean bChanged = FALSE;

    for (GList *lAccount = lAccountIds; lAccount != NULL; lAccount = lAccount->next)
    {
        AgAccount *pAccount = ag_manager_get_account (pPrivate->pAccountsManager, GPOINTER_TO_UINT (lAccount->data));

        if (pAccount != NULL)
        {
            const gchar *sAccountName = ag_account_get_display_name (pAccount);

            if (sAccountName != NULL)
                g_hash_table_add (dEmails, g_strdup (sAccountName));
            g_object_unref (pAccount);
        }
    }

    ag_manager_list_free (lAccountIds);

    if (g_hash_table_size (dEmails) != g_hash_table_size (pPrivate->dMyEmails))
    {
        bChanged = TRUE;
    }
    else
    {
        GHashTableIter cIter;
        gpointer pKey;

        g_hash_table_iter_init (&cIter, dEmails);

        while (g_hash_table_iter_next (&cIter, &pKey, NULL))
        {
            if (!g_hash_table_contains (pPrivate->dMyEmails, pKey))
            {
                bChanged = TRUE;

                break;
            }
        }
    }

    if (bChanged)
    {
        g_hash_table_unref (pPrivate->dMyEmails);
        pPrivate->dMyEmails = dEmails;
        datetimeEdsEngineSetDirtySoon (pEngine);
    }
    else
    {
        g_hash_table_unref (dEmails);
    }
}

static void datetimeEdsEngineOnAccountsChanged (AgManager *pManager G_GNUC_UNUSED, guint nAccountId G_GNUC_UNUSED, gpointer pUserData)
{
    datetimeEdsEngineReloadMyEmails (DATETIME_EDS_ENGINE (pUserData));
}

static void datetimeEdsEngineOnViewObjectsChanged (ECalClientView *pView G_GNUC_UNUSED, gpointer pObjects G_GNUC_UNUSED, gpointer pUserData)
{
    g_debug ("EDS view objects changed");
    datetimeEdsEngineSetDirtySoon (DATETIME_EDS_ENGINE (pUserData));
}

static void datetimeEdsEngineOnClientViewReady (GObject *pClient, GAsyncResult *pResult, gpointer pUserData)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pUserData);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    GError *pError = NULL;
    ECalClientView *pView = NULL;

    if (e_cal_client_get_view_finish (E_CAL_CLIENT (pClient), pResult, &pView, &pError))
    {
        if (pPrivate->bShutdown)
        {
            g_clear_object (&pView);
        }
        else
        {
            ESource *pSource = e_client_get_source (E_CLIENT (pClient));

            e_cal_client_view_set_flags (pView, E_CAL_CLIENT_VIEW_FLAGS_NONE, NULL);
            e_cal_client_view_start (pView, &pError);
            g_hash_table_replace (pPrivate->dViews, g_object_ref (pSource), pView);
            g_signal_connect (pView, "objects-added", G_CALLBACK (datetimeEdsEngineOnViewObjectsChanged), pEngine);
            g_signal_connect (pView, "objects-modified", G_CALLBACK (datetimeEdsEngineOnViewObjectsChanged), pEngine);
            g_signal_connect (pView, "objects-removed", G_CALLBACK (datetimeEdsEngineOnViewObjectsChanged), pEngine);
            g_debug ("got a view for %s", e_cal_client_get_local_attachment_store (E_CAL_CLIENT (pClient)));
            g_debug ("view connected; calling set_dirty_soon()");
            datetimeEdsEngineSetDirtySoon (pEngine);
        }
    }
    else if (pError != NULL && !g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    {
        g_warning ("Cannot get View to EDS client: %s", pError->message);
    }

    g_clear_error (&pError);
    g_object_unref (pEngine);
}

static void datetimeEdsEngineOnClientConnected (GObject *pSourceObject G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pUserData);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    GError *pError = NULL;
    EClient *pClient = e_cal_client_connect_finish (pResult, &pError);

    if (pError != NULL)
    {
        if (!g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED))
            g_warning ("Cannot connect to EDS source: %s", pError->message);
        g_clear_error (&pError);
    }
    else if (pClient != NULL && !pPrivate->bShutdown)
    {
        ESource *pSource = e_client_get_source (pClient);
        ECalClient *pCalClient = E_CAL_CLIENT (pClient);

        g_debug ("got a client for %s", e_cal_client_get_local_attachment_store (pCalClient));
        g_hash_table_replace (pPrivate->dClients, g_object_ref (pSource), pCalClient);

        e_cal_client_get_view (pCalClient,
                              "#t",
                              pPrivate->pCancellable,
                              datetimeEdsEngineOnClientViewReady,
                              g_object_ref (pEngine));

        g_debug ("client connected; calling set_dirty_soon()");
        datetimeEdsEngineSetDirtySoon (pEngine);
    }
    else
    {
        g_clear_object (&pClient);
    }

    g_object_unref (pEngine);
}

static void datetimeEdsEngineDisableSource (DatetimeEdsEngine *pEngine, ESource *pSource)
{
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    ECalClientView *pView = g_hash_table_lookup (pPrivate->dViews, pSource);
    ECalClient *pClient = g_hash_table_lookup (pPrivate->dClients, pSource);

    if (pView != NULL)
    {
        e_cal_client_view_stop (pView, NULL);
        guint nDisconnected = g_signal_handlers_disconnect_by_data (pView, pEngine);
        g_warn_if_fail (nDisconnected == 3);
        g_hash_table_remove (pPrivate->dViews, pSource);
        datetimeEdsEngineSetDirtySoon (pEngine);
    }

    if (pClient != NULL)
    {
        g_hash_table_remove (pPrivate->dClients, pSource);
        datetimeEdsEngineSetDirtySoon (pEngine);
    }
}



static void datetimeEdsEngineOnSourceEnabled (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource, gpointer pUserData)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pUserData);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    ECalClientSourceType eSourceType = E_CAL_CLIENT_SOURCE_TYPE_EVENTS;
    gboolean bClientWanted = FALSE;
    const gchar *sSourceUid = e_source_get_uid (pSource);

    if (pPrivate->bShutdown || g_hash_table_contains (pPrivate->dClients, pSource))
        return;

    if (e_source_has_extension (pSource, E_SOURCE_EXTENSION_CALENDAR))
    {
        eSourceType = E_CAL_CLIENT_SOURCE_TYPE_EVENTS;
        bClientWanted = TRUE;
    }
    else if (e_source_has_extension (pSource, E_SOURCE_EXTENSION_TASK_LIST))
    {
        eSourceType = E_CAL_CLIENT_SOURCE_TYPE_TASKS;
        bClientWanted = TRUE;
    }

    if (bClientWanted)
    {
        g_debug ("%s connecting a client to source %s", G_STRFUNC, sSourceUid);

        e_cal_client_connect (pSource,
                             eSourceType,
#if EDS_CHECK_VERSION(3,13,90)
                             -1,
#endif
                             pPrivate->pCancellable,
                             datetimeEdsEngineOnClientConnected,
                             g_object_ref (pEngine));
    }
    else
    {
        g_debug ("%s not using source %s -- no tasks/calendar", G_STRFUNC, sSourceUid);
    }
}

static void datetimeEdsEngineRemoveSource (DatetimeEdsEngine *pEngine, ESource *pSource)
{
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    datetimeEdsEngineDisableSource (pEngine, pSource);

    if (g_hash_table_remove (pPrivate->dSources, pSource))
        datetimeEdsEngineSetDirtySoon (pEngine);
}

static void datetimeEdsEngineOnSourceAdded (ESourceRegistry *pRegistry, ESource *pSource, gpointer pUserData)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pUserData);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    if (pPrivate->bShutdown || g_hash_table_contains (pPrivate->dSources, pSource))
        return;

    g_hash_table_add (pPrivate->dSources, g_object_ref (pSource));

    if (e_source_get_enabled (pSource))
        datetimeEdsEngineOnSourceEnabled (pRegistry, pSource, pUserData);
}

static void datetimeEdsEngineOnSourceDisabled (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource, gpointer pUserData)
{
    datetimeEdsEngineDisableSource (DATETIME_EDS_ENGINE (pUserData), pSource);
}

static void datetimeEdsEngineOnSourceRemoved (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource, gpointer pUserData)
{
    datetimeEdsEngineRemoveSource (DATETIME_EDS_ENGINE (pUserData), pSource);
}

static void datetimeEdsEngineOnSourceChanged (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource G_GNUC_UNUSED, gpointer pUserData)
{
    g_debug ("source changed; calling set_dirty_soon()");
    datetimeEdsEngineSetDirtySoon (DATETIME_EDS_ENGINE (pUserData));
}





static void datetimeEdsEngineAddSourcesByExtension (DatetimeEdsEngine *pEngine, const gchar *extension)
{
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    GList *lSources = e_source_registry_list_sources (pPrivate->pSourceRegistry, extension);

    for (GList *lSource = lSources; lSource != NULL; lSource = lSource->next)
        datetimeEdsEngineOnSourceAdded (pPrivate->pSourceRegistry, E_SOURCE (lSource->data), pEngine);

    g_list_free_full (lSources, g_object_unref);
}

static void datetimeEdsEngineOnSourceRegistryReady (GObject *pSource G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pUserData);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    GError *pError = NULL;
    ESourceRegistry *pRegistry = e_source_registry_new_finish (pResult, &pError);

    if (pError != NULL)
    {
        if (!g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED))
            g_warning ("Cannot show EDS appointments: %s", pError->message);
        g_clear_error (&pError);
    }
    else if (pRegistry != NULL && !pPrivate->bShutdown)
    {
        pPrivate->pSourceRegistry = pRegistry;
        g_signal_connect (pRegistry, "source-added", G_CALLBACK (datetimeEdsEngineOnSourceAdded), pEngine);
        g_signal_connect (pRegistry, "source-removed", G_CALLBACK (datetimeEdsEngineOnSourceRemoved), pEngine);
        g_signal_connect (pRegistry, "source-changed", G_CALLBACK (datetimeEdsEngineOnSourceChanged), pEngine);
        g_signal_connect (pRegistry, "source-disabled", G_CALLBACK (datetimeEdsEngineOnSourceDisabled), pEngine);
        g_signal_connect (pRegistry, "source-enabled", G_CALLBACK (datetimeEdsEngineOnSourceEnabled), pEngine);

        datetimeEdsEngineAddSourcesByExtension (pEngine, E_SOURCE_EXTENSION_CALENDAR);
        datetimeEdsEngineAddSourcesByExtension (pEngine, E_SOURCE_EXTENSION_TASK_LIST);
    }
    else
    {
        g_clear_object (&pRegistry);
    }

    g_object_unref (pEngine);
}

static void datetime_eds_engine_dispose (GObject *pObject)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pObject);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    datetime_eds_engine_shutdown (pEngine);
    g_clear_object (&pPrivate->pSourceRegistry);
    g_clear_object (&pPrivate->pAccountsManager);
    g_clear_object (&pPrivate->pCancellable);

    G_OBJECT_CLASS (datetime_eds_engine_parent_class)->dispose (pObject);
}

static void datetime_eds_engine_finalize (GObject *pObject)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pObject);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    g_clear_pointer (&pPrivate->dSources, g_hash_table_unref);
    g_clear_pointer (&pPrivate->dClients, g_hash_table_unref);
    g_clear_pointer (&pPrivate->dViews, g_hash_table_unref);
    g_clear_pointer (&pPrivate->dMyEmails, g_hash_table_unref);

    G_OBJECT_CLASS (datetime_eds_engine_parent_class)->finalize (pObject);
}

static void datetime_eds_engine_constructed (GObject *pObject)
{
    DatetimeEdsEngine *pEngine = DATETIME_EDS_ENGINE (pObject);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    G_OBJECT_CLASS (datetime_eds_engine_parent_class)->constructed (pObject);

    pPrivate->pAccountsManager = ag_manager_new ();
    datetimeEdsEngineReloadMyEmails (pEngine);
    g_signal_connect (pPrivate->pAccountsManager, "account-created", G_CALLBACK (datetimeEdsEngineOnAccountsChanged), pEngine);
    g_signal_connect (pPrivate->pAccountsManager, "account-deleted", G_CALLBACK (datetimeEdsEngineOnAccountsChanged), pEngine);
    g_signal_connect (pPrivate->pAccountsManager, "account-updated", G_CALLBACK (datetimeEdsEngineOnAccountsChanged), pEngine);

    pPrivate->pCancellable = g_cancellable_new ();
    e_source_registry_new (pPrivate->pCancellable,
                           datetimeEdsEngineOnSourceRegistryReady,
                           g_object_ref (pEngine));
}

static void datetime_eds_engine_class_init (DatetimeEdsEngineClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->constructed = datetime_eds_engine_constructed;
    pObjectClass->dispose = datetime_eds_engine_dispose;
    pObjectClass->finalize = datetime_eds_engine_finalize;

    g_nSignals[SIGNAL_CHANGED] = g_signal_new ("changed",
                                               G_TYPE_FROM_CLASS (pClass),
                                               G_SIGNAL_RUN_LAST,
                                               0,
                                               NULL,
                                               NULL,
                                               NULL,
                                               G_TYPE_NONE,
                                               0);
}

static void datetime_eds_engine_init (DatetimeEdsEngine *pEngine)
{
    pEngine->pPrivate = datetime_eds_engine_get_instance_private (pEngine);
    DatetimeEdsEnginePrivate *pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    pPrivate->dSources = g_hash_table_new_full (g_direct_hash, g_direct_equal, g_object_unref, NULL);
    pPrivate->dClients = g_hash_table_new_full (g_direct_hash, g_direct_equal, g_object_unref, g_object_unref);
    pPrivate->dViews = g_hash_table_new_full (g_direct_hash, g_direct_equal, g_object_unref, g_object_unref);
    pPrivate->dMyEmails = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
}

DatetimeEdsEngine* datetime_eds_engine_new (void)
{
    return g_object_new (DATETIME_TYPE_EDS_ENGINE, NULL);
}

void datetime_eds_engine_shutdown (DatetimeEdsEngine *pEngine)
{
    DatetimeEdsEnginePrivate *pPrivate;

    g_return_if_fail (DATETIME_IS_EDS_ENGINE (pEngine));

    pPrivate = datetimeEdsEngineGetPrivate (pEngine);

    if (pPrivate->bShutdown)
        return;

    pPrivate->bShutdown = TRUE;

    if (pPrivate->pCancellable != NULL)
        g_cancellable_cancel (pPrivate->pCancellable);

    if (pPrivate->nRebuildTag != 0)
    {
        g_source_remove (pPrivate->nRebuildTag);
        pPrivate->nRebuildTag = 0;
        pPrivate->tRebuildDeadline = 0;
    }

    if (pPrivate->pSourceRegistry != NULL)
        g_signal_handlers_disconnect_by_data (pPrivate->pSourceRegistry, pEngine);

    if (pPrivate->pAccountsManager != NULL)
        g_signal_handlers_disconnect_by_data (pPrivate->pAccountsManager, pEngine);

    while (g_hash_table_size (pPrivate->dSources) > 0)
    {
        GHashTableIter cIter;
        gpointer pSource;

        g_hash_table_iter_init (&cIter, pPrivate->dSources);

        if (!g_hash_table_iter_next (&cIter, &pSource, NULL))
            break;

        datetimeEdsEngineRemoveSource (pEngine, E_SOURCE (pSource));
    }
}

void datetime_eds_engine_get_appointments (DatetimeEdsEngine *pEngine, GDateTime *pBegin, GDateTime *pEnd, DatetimeTimezone *pTimezoneProvider, DatetimeEngineAppointmentsReadyFunc pCallback, gpointer pUserData)
{
    DatetimeEdsEnginePrivate *pPrivate;
    gchar *sTimezone = NULL;
    ICalTimezone *pDefaultTimezone = NULL;
    GTimeZone *pTimezone;
    AppointmentTask *pTask;
    gchar *sBegin;
    gchar *sEnd;
    GHashTableIter cIter;
    gpointer pKey;
    gpointer pValue;

    g_return_if_fail (DATETIME_IS_EDS_ENGINE (pEngine));
    g_return_if_fail (pBegin != NULL);
    g_return_if_fail (pEnd != NULL);
    g_return_if_fail (DATETIME_IS_TIMEZONE (pTimezoneProvider));
    g_return_if_fail (pCallback != NULL);

    pPrivate = datetimeEdsEngineGetPrivate (pEngine);
    g_object_get (pTimezoneProvider, "timezone", &sTimezone, NULL);
    pTimezone = datetimeEdsEngineTimezoneFromName (sTimezone, NULL, NULL, &pDefaultTimezone);
    g_free (sTimezone);

    if (pTimezone == NULL)
        pTimezone = g_time_zone_new_local ();

    sBegin = datetime_format (pBegin, "%F %T");
    sEnd = datetime_format (pEnd, "%F %T");
    g_debug ("getting all appointments from [%s ... %s]", sBegin, sEnd);
    g_free (sBegin);
    g_free (sEnd);

    g_debug ("default_timezone is %s", pDefaultTimezone != NULL ? i_cal_timezone_get_display_name (pDefaultTimezone) : "null");

    pTask = g_new0 (AppointmentTask, 1);
    pTask->nRefCount = 1;
    pTask->pEngine = g_object_ref (pEngine);
    pTask->pDefaultTimezone = pDefaultTimezone;
    pTask->pTimezone = pTimezone;
    pTask->pBegin = g_date_time_ref (pBegin);
    pTask->pEnd = g_date_time_ref (pEnd);
    pTask->lAppointments = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);
    pTask->pCallback = pCallback;
    pTask->pUserData = pUserData;

    if (!pPrivate->bShutdown)
    {
        g_hash_table_iter_init (&cIter, pPrivate->dClients);

        while (g_hash_table_iter_next (&cIter, &pKey, &pValue))
        {
            ESource *pSource = E_SOURCE (pKey);
            ECalClient *pClient = E_CAL_CLIENT (pValue);
            const gchar *sExtension = NULL;
            ESourceSelectable *pSelectable;
            const gchar *sColor;

            if (pDefaultTimezone != NULL)
                e_cal_client_set_default_timezone (pClient, pDefaultTimezone);

            g_debug ("calling e_cal_client_generate_instances for %p", (void *) pClient);

            if (e_source_has_extension (pSource, E_SOURCE_EXTENSION_CALENDAR))
                sExtension = E_SOURCE_EXTENSION_CALENDAR;

            else if (e_source_has_extension (pSource, E_SOURCE_EXTENSION_TASK_LIST))
                sExtension = E_SOURCE_EXTENSION_TASK_LIST;

            if (sExtension == NULL)
                continue;

            pSelectable = E_SOURCE_SELECTABLE (e_source_get_extension (pSource, sExtension));

            if (!e_source_selectable_get_selected (pSelectable))
            {
                g_debug ("Source is not selected, ignore it: %s", e_source_get_display_name (pSource));

                continue;
            }

            sColor = e_source_selectable_get_color (pSelectable);
            ClientSubtask *pSubtask = g_new0 (ClientSubtask, 1);

            g_atomic_int_inc (&pTask->nRefCount);
            pSubtask->pTask = pTask;
            pSubtask->pClient = g_object_ref (pClient);
            pSubtask->pCancellable = g_object_ref (pPrivate->pCancellable);
            pSubtask->sColor = g_strdup (sColor);
            pSubtask->lParentUids = g_ptr_array_new_with_free_func (g_free);
            pSubtask->dParentUids = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);

            e_cal_client_generate_instances (pClient,
                                             datetime_to_unix (pBegin),
                                             datetime_to_unix (pEnd),
                                             pPrivate->pCancellable,
                                             datetimeEdsEngineOnEventGenerated,
                                             pSubtask,
                                             datetimeEdsEngineOnEventGeneratedListReady);
        }
    }

    appointmentTaskUnref (pTask);
}


