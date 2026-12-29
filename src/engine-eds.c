#include <libecal/libecal.h>
#include <libical/ical.h>
#include <libical/icaltime.h>
#include <string.h>
#include <time.h>
#include "engine-eds.h"
#include "date-time.h"
#include "utils.h"

G_DEFINE_TYPE_WITH_PRIVATE (EdsEngine, edsEngine, G_TYPE_OBJECT)

typedef struct
{
    gint nRefCount;
    EdsEngine *pEngine;
    ICalTimezone *pDefaultTimezone;
    GTimeZone *pTimezone;
    GDateTime *pBegin;
    GDateTime *pEnd;
    GPtrArray *lAppointments;
    EdsEngineAppointmentsReadyFunc pCallback;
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

enum
{
    SIGNAL_CHANGED,
    N_SIGNALS
};

static guint m_lSignals[N_SIGNALS];

static void appointmentIntervalFree (AppointmentInterval *pInterval)
{
    if (pInterval == NULL)
    {
        return;
    }

    g_clear_pointer (&pInterval->pBegin, g_date_time_unref);
    g_clear_pointer (&pInterval->pEnd, g_date_time_unref);
    g_free (pInterval);
}

static gint appointmentCompare (gconstpointer pFirstData, gconstpointer pSecondData)
{
    const Appointment *pFirst = *(Appointment * const *) pFirstData;
    const Appointment *pSecond = *(Appointment * const *) pSecondData;

    if (pFirst->pBegin == NULL)
    {
        return pSecond->pBegin == NULL ? 0 : -1;
    }

    if (pSecond->pBegin == NULL)
    {
        return 1;
    }

    return datetimeCompare (pFirst->pBegin, pSecond->pBegin);
}

static void appointmentTaskUnref (AppointmentTask *pTask)
{
    gboolean bZero = g_atomic_int_dec_and_test (&pTask->nRefCount);

    if (!bZero)
    {
        return;
    }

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

static gboolean setDirtyNowStatic (gpointer pUserData)
{
    EdsEngine *self = EDS_ENGINE (pUserData);

    self->pPrivate->nRebuildTag = 0;
    self->pPrivate->tRebuildDeadline = 0;

    if (!self->pPrivate->bShutdown)
    {
        g_signal_emit (self, m_lSignals[SIGNAL_CHANGED], 0);
    }

    return G_SOURCE_REMOVE;
}

static void setDirtySoon (EdsEngine *self)
{
    if (self->pPrivate->bShutdown)
    {
        return;
    }

    time_t nNow = time (NULL);

    if (self->pPrivate->tRebuildDeadline == 0)
    {
        self->pPrivate->tRebuildDeadline = nNow + 60;
        self->pPrivate->nRebuildTag = g_timeout_add_seconds (1, setDirtyNowStatic, self);
    }
    else if (nNow < self->pPrivate->tRebuildDeadline)
    {
        if (self->pPrivate->nRebuildTag != 0)
        {
            g_source_remove (self->pPrivate->nRebuildTag);
        }

        self->pPrivate->nRebuildTag = g_timeout_add_seconds (1, setDirtyNowStatic, self);
    }
}

static GTimeZone* timezoneFromName (const gchar *sId, ECalClient *pClient, GCancellable *pCancellable, ICalTimezone **pIcalTimezone)
{
    if (sId == NULL)
    {
        return NULL;
    }

    ICalTimezone *pICalTimezone = i_cal_timezone_get_builtin_timezone_from_tzid (sId);

    if (pICalTimezone == NULL)
    {
        pICalTimezone = i_cal_timezone_get_builtin_timezone (sId);
    }

    if (pClient != NULL && pICalTimezone == NULL)
    {
        e_cal_client_get_timezone_sync (pClient, sId, &pICalTimezone, pCancellable, NULL);
    }

    if (pIcalTimezone != NULL)
    {
        *pIcalTimezone = pICalTimezone;
    }

    const gchar *sIdentifier = NULL;

    if (pICalTimezone != NULL)
    {
        sIdentifier = i_cal_timezone_get_display_name (pICalTimezone);

        if (sIdentifier == NULL)
        {
            sIdentifier = i_cal_timezone_get_location (pICalTimezone);
        }
    }

    if (sIdentifier != NULL)
    {
        const gchar *sKey = "/freeassociation.sourceforge.net/";
        const gchar *sMatch = strstr (sIdentifier, sKey);

        if (sMatch != NULL)
        {
            sIdentifier = sMatch + strlen (sKey);
            sKey = "Tzfile/";
            sMatch = strstr (sIdentifier, sKey);

            if (sMatch != NULL)
            {
                sIdentifier = sMatch + strlen (sKey);
            }
        }
    }

    if (sIdentifier == NULL)
    {
        g_warning ("Unrecognized TZID: '%s'", sId);

        return NULL;
    }

    GTimeZone *pTimezone = g_time_zone_new_identifier (sIdentifier);

    if (pTimezone == NULL)
    {
        pTimezone = g_time_zone_new_utc ();
    }

    return pTimezone;
}

static gboolean onEventGenerated (ICalComponent *pIcalComponent, ICalTime *pStart G_GNUC_UNUSED, ICalTime *pEnd G_GNUC_UNUSED, gpointer pUserData, GCancellable *pCancellable G_GNUC_UNUSED, GError **pError G_GNUC_UNUSED)
{
    ICalComponent *pComponentClone = i_cal_component_clone (pIcalComponent);
    ECalComponent *pComponent = e_cal_component_new_from_icalcomponent (pComponentClone);
    GSList *lAlarmUids = e_cal_component_get_alarm_uids (pComponent);

    for (GSList *lAlarm = lAlarmUids; lAlarm != NULL; lAlarm = lAlarm->next)
    {
        const gchar *sAlarmUid = lAlarm->data;
        ECalComponentAlarm *pAlarm = e_cal_component_get_alarm (pComponent, sAlarmUid);

        if (pAlarm != NULL)
        {
            ECalComponentAlarm *pReplacement = NULL;
            ECalComponentAlarmTrigger *pTrigger = e_cal_component_alarm_get_trigger (pAlarm);
            ECalComponentAlarmTriggerKind eKind = E_CAL_COMPONENT_ALARM_TRIGGER_NONE;

            if (pTrigger != NULL)
            {
                eKind = e_cal_component_alarm_trigger_get_kind (pTrigger);
            }

            if (pTrigger == NULL || eKind == E_CAL_COMPONENT_ALARM_TRIGGER_NONE)
            {
                ECalComponentAlarm *pCopy = e_cal_component_alarm_copy (pAlarm);
                ICalDuration *pDuration = i_cal_duration_new_null_duration ();
                ECalComponentAlarmTrigger *pNewTrigger = e_cal_component_alarm_trigger_new_relative (E_CAL_COMPONENT_ALARM_TRIGGER_RELATIVE_START, pDuration);
                e_cal_component_alarm_trigger_set_duration (pNewTrigger, pDuration);
                e_cal_component_alarm_set_trigger (pCopy, pNewTrigger);
                pReplacement = pCopy;
                e_cal_component_alarm_trigger_free (pNewTrigger);
                g_clear_object (&pDuration);
            }

            if (pReplacement != NULL)
            {
                e_cal_component_remove_alarm (pComponent, sAlarmUid);
                e_cal_component_add_alarm (pComponent, pReplacement);
                e_cal_component_alarm_free (pReplacement);
            }

            e_cal_component_alarm_free (pAlarm);
        }
    }

    g_slist_free_full (lAlarmUids, g_free);
    const gchar *sUid = i_cal_component_get_uid (pIcalComponent);
    ClientSubtask *pSubtask = pUserData;
    gboolean bInstance = e_cal_component_is_instance (pComponent);

    if (bInstance && sUid != NULL)
    {
        gboolean bContains = g_hash_table_contains (pSubtask->dParentUids, sUid);

        if (!bContains)
        {
            gchar *sIdCopy1 = g_strdup (sUid);
            g_hash_table_add (pSubtask->dParentUids, sIdCopy1);
            gchar *sIdCopy2 = g_strdup (sUid);
            g_ptr_array_add (pSubtask->lParentUids, sIdCopy2);
        }

        pSubtask->lInstanceComponents = g_list_append (pSubtask->lInstanceComponents, pComponent);
    }
    else
    {
        pSubtask->lComponents = g_list_append (pSubtask->lComponents, pComponent);
    }

    return TRUE;
}

static gboolean isComponentInteresting (EdsEngine *self, ECalComponent *pComponent)
{
    ECalComponentVType eType = e_cal_component_get_vtype (pComponent);

    if (eType != E_CAL_COMPONENT_EVENT && eType != E_CAL_COMPONENT_TODO)
    {
        return FALSE;
    }

    ICalPropertyStatus eStatus = e_cal_component_get_status (pComponent);

    if (eStatus == I_CAL_STATUS_COMPLETED || eStatus == I_CAL_STATUS_CANCELLED)
    {
        return FALSE;
    }

    GSList *lAttendees = e_cal_component_get_attendees (pComponent);
    gboolean bDeclined = FALSE;

    for (GSList *lAttendee = lAttendees; lAttendee != NULL; lAttendee = lAttendee->next)
    {
        ECalComponentAttendee *pAttendee = lAttendee->data;
        const gchar *sValue = e_cal_component_attendee_get_value (pAttendee);

        if (sValue != NULL)
        {
            gboolean bPrefix = g_str_has_prefix (sValue, "mailto:");

            if (bPrefix)
            {
                gboolean bMyMail = g_hash_table_contains (self->pPrivate->dMyEmails, sValue + 7);

                if (bMyMail)
                {
                    bDeclined = e_cal_component_attendee_get_partstat (pAttendee) == I_CAL_PARTSTAT_DECLINED;

                    break;
                }
            }
        }
    }

    g_slist_free_full (lAttendees, (GDestroyNotify) e_cal_component_attendee_free);

    return !bDeclined;
}

static GDateTime* getComponentDatetime (ECalClient *pClient, GCancellable *pCancellable, ECalComponent *pComponent, gboolean bStart, GTimeZone *pTimezone)
{
    ECalComponentDateTime *pComponentDateTime = bStart ? e_cal_component_get_dtstart (pComponent) : e_cal_component_get_dtend (pComponent);
    GDateTime *pDateTime = NULL;

    if (pComponentDateTime != NULL)
    {
        ICalTime *pValue = e_cal_component_datetime_get_value (pComponentDateTime);

        if (pValue != NULL)
        {
            ICalTimezone *pICalTimezone = i_cal_time_get_timezone (pValue);
            const gchar *sId = NULL;

            if (pICalTimezone != NULL)
            {
                sId = i_cal_timezone_get_tzid (pICalTimezone);
            }

            GTimeZone *pTimezoneNew = timezoneFromName (sId, pClient, pCancellable, NULL);

            if (pTimezoneNew == NULL)
            {
                pTimezoneNew = g_time_zone_ref (pTimezone);
            }

            gint nYear = i_cal_time_get_year (pValue);
            gint nMonth = i_cal_time_get_month (pValue);
            gint nDay = i_cal_time_get_day (pValue);
            gint nHour = i_cal_time_get_hour (pValue);
            gint nMinute = i_cal_time_get_minute (pValue);
            gint nSecond = i_cal_time_get_second (pValue);
            pDateTime = datetimeNew (pTimezoneNew, nYear, nMonth, nDay, nHour, nMinute, nSecond);
            g_time_zone_unref (pTimezoneNew);
        }
        else if (!bStart)
        {
            pDateTime = NULL;
        }

        e_cal_component_datetime_free (pComponentDateTime);
    }

    return pDateTime;
}

static Appointment* getAppointment (ECalClient *pClient, GCancellable *pCancellable, ECalComponent *pComponent, GTimeZone *pTimezone)
{
    GDateTime *pBegin = getComponentDatetime (pClient, pCancellable, pComponent, TRUE, pTimezone);
    GDateTime *pEnd = getComponentDatetime (pClient, pCancellable, pComponent, FALSE, pTimezone);

    if (pEnd == NULL && pBegin != NULL)
    {
        pEnd = g_date_time_ref (pBegin);
    }

    const gchar *sUid = e_cal_component_get_uid (pComponent);
    ECalComponentText *pSummary = e_cal_component_get_summary (pComponent);
    const gchar *sSummary = NULL;

    if (pSummary != NULL)
    {
        sSummary = e_cal_component_text_get_value (pSummary);
    }

    Appointment *pAppointment = appointmentNew (sUid, NULL, sSummary, pBegin, pEnd);
    gchar *sBegin = NULL;

    if (pBegin != NULL)
    {
        sBegin = datetimeFormat (pBegin, "%F %T %z");
    }
    else
    {
        sBegin = g_strdup ("");
    }

    gchar *sEnd = NULL;

    if (pEnd != NULL)
    {
        sEnd = datetimeFormat (pEnd, "%F %T %z");
    }
    else
    {
        sEnd = g_strdup ("");
    }

    ICalComponent *pICalComponent = e_cal_component_get_icalcomponent (pComponent);
    gchar *sComponent = i_cal_component_as_ical_string (pICalComponent);
    g_debug ("%s got appointment from %s to %s: %s", G_STRLOC, sBegin, sEnd, sComponent);

    g_free (sBegin);
    g_free (sEnd);
    g_clear_pointer (&pSummary, e_cal_component_text_free);
    g_clear_pointer (&pBegin, g_date_time_unref);
    g_clear_pointer (&pEnd, g_date_time_unref);

    return pAppointment;
}

static gboolean isAlarmInteresting (ECalComponentAlarm *pAlarm)
{
    if (pAlarm == NULL)
    {
        return FALSE;
    }

    ECalComponentAlarmAction eAction = e_cal_component_alarm_get_action (pAlarm);

    return eAction == E_CAL_COMPONENT_ALARM_AUDIO || eAction == E_CAL_COMPONENT_ALARM_DISPLAY;
}

static gint appointmentIntervalCompare (gconstpointer pFirstData, gconstpointer pSecondData)
{
    const AppointmentInterval *pFirst = *(AppointmentInterval * const *) pFirstData;
    const AppointmentInterval *pSecond = *(AppointmentInterval * const *) pSecondData;
    gint nComparison = datetimeCompare (pFirst->pBegin, pSecond->pBegin);

    if (nComparison == 0)
    {
        nComparison = datetimeCompare (pFirst->pEnd, pSecond->pEnd);
    }

    return nComparison;
}

static gint sortEventsByStartDate (gconstpointer pFirstData, gconstpointer pSecondData)
{
    ECalComponent *pFirst = E_CAL_COMPONENT (pFirstData);
    ECalComponent *pSecond = E_CAL_COMPONENT (pSecondData);
    ECalComponentDateTime *pFirstDateTime = e_cal_component_get_dtstart (pFirst);
    ECalComponentDateTime *pSecondDateTime = e_cal_component_get_dtstart (pSecond);
    ICalTime *pFirstValue = NULL;

    if (pFirstDateTime != NULL)
    {
        pFirstValue = e_cal_component_datetime_get_value (pFirstDateTime);
    }

    ICalTime *pSecondValue = NULL;

    if (pSecondDateTime != NULL)
    {
        pSecondValue = e_cal_component_datetime_get_value (pSecondDateTime);
    }

    time_t tFirst = 0;

    if (pFirstValue != NULL)
    {
        tFirst = i_cal_time_as_timet (pFirstValue);
    }

    time_t tSecond = 0;

    if (pSecondValue != NULL)
    {
        tSecond = i_cal_time_as_timet (pSecondValue);
    }

    gint nResult = tFirst < tSecond ? -1 : (tFirst > tSecond ? 1 : 0);

    g_clear_pointer (&pFirstDateTime, e_cal_component_datetime_free);
    g_clear_pointer (&pSecondDateTime, e_cal_component_datetime_free);

    return nResult;
}

static void fetchDetachedInstances (GObject *pSource G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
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
                    gboolean bEqual = e_cal_component_id_equal (pInstanceId, pComponentId);

                    if (bEqual)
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
        static const ECalComponentAlarmAction eOmit[] = {(ECalComponentAlarmAction) -1};
        gint64 nBegin = datetimeToUnix (pSubtask->pTask->pBegin);
        gint64 nEnd = datetimeToUnix (pSubtask->pTask->pEnd);
        GSList *lComponentAlarms = NULL;
        e_cal_util_generate_alarms_for_list (pSubtask->lInstanceComponents, nBegin, nEnd, (ECalComponentAlarmAction *) eOmit, &lComponentAlarms, e_cal_client_tzlookup_cb, pSubtask->pClient, NULL);
        e_cal_util_generate_alarms_for_list (pSubtask->lComponents, nBegin, nEnd, (ECalComponentAlarmAction *) eOmit, &lComponentAlarms, e_cal_client_tzlookup_cb, pSubtask->pClient, pSubtask->pTask->pDefaultTimezone);

        for (GSList *lAlarm = lComponentAlarms; lAlarm != NULL; lAlarm = lAlarm->next)
        {
            ECalComponent *pComponent = e_cal_component_alarms_get_component (lAlarm->data);
            gboolean bInteresting = isComponentInteresting (pSubtask->pTask->pEngine, pComponent);

            if (!bInteresting)
            {
                return;
            }

            Appointment *pBaseline = getAppointment (pSubtask->pClient, pSubtask->pCancellable, pComponent, pSubtask->pTask->pTimezone);
            g_free (pBaseline->sColor);
            pBaseline->sColor = g_strdup (pSubtask->sColor);
            GPtrArray *lInstances = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentIntervalFree);
            GSList *lAlarmInstances = e_cal_component_alarms_get_instances (lAlarm->data);

            for (GSList *lInstance = lAlarmInstances; lInstance != NULL; lInstance = lInstance->next)
            {
                ECalComponentAlarmInstance *pAlarmInstance = lInstance->data;
                const gchar *sUid = e_cal_component_alarm_instance_get_uid (pAlarmInstance);
                ECalComponentAlarm *pAlarm = e_cal_component_get_alarm (pComponent, sUid);
                gboolean bInteresting = isAlarmInteresting (pAlarm);

                if (bInteresting)
                {
                    AppointmentInterval *pInterval = g_new0 (AppointmentInterval, 1);
                    gint64 tBegin = e_cal_component_alarm_instance_get_occur_start (pAlarmInstance);
                    gint64 tEnd = e_cal_component_alarm_instance_get_occur_end (pAlarmInstance);
                    gboolean bDuplicate = FALSE;

                    pInterval->pBegin = datetimeNewFromUnix (pSubtask->pTask->pTimezone, tBegin);
                    pInterval->pEnd = datetimeNewFromUnix (pSubtask->pTask->pTimezone, tEnd);

                    for (guint nIndex = 0; nIndex < lInstances->len; nIndex++)
                    {
                        AppointmentInterval *pExisting = g_ptr_array_index (lInstances, nIndex);
                        gint nBeginComp = datetimeCompare (pInterval->pBegin, pExisting->pBegin);

                        if (nBeginComp == 0)
                        {
                            gint nEndComp = datetimeCompare (pInterval->pEnd, pExisting->pEnd);

                            if (nEndComp == 0)
                            {
                                bDuplicate = TRUE;

                                break;
                            }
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

        pSubtask->lComponents = g_list_concat (pSubtask->lComponents, pSubtask->lInstanceComponents);
        pSubtask->lInstanceComponents = NULL;
        pSubtask->lComponents = g_list_sort (pSubtask->lComponents, sortEventsByStartDate);

        for (GList *lComponent = pSubtask->lComponents; lComponent != NULL; lComponent = lComponent->next)
        {
            ECalComponent *pComponent = E_CAL_COMPONENT (lComponent->data);
            gboolean bValidAlarms = FALSE;
            gboolean bAlarms = e_cal_component_has_alarms (pComponent);

            if (bAlarms)
            {
                GSList *lUids = e_cal_component_get_alarm_uids (pComponent);

                for (GSList *lUid = lUids; lUid != NULL; lUid = lUid->next)
                {
                    ECalComponentAlarm *pAlarm = e_cal_component_get_alarm (pComponent, lUid->data);
                    bValidAlarms = isAlarmInteresting (pAlarm);
                    g_clear_pointer (&pAlarm, e_cal_component_alarm_free);

                    if (bValidAlarms)
                    {
                        break;
                    }
                }

                g_slist_free_full (lUids, g_free);
            }

            if (!bValidAlarms)
            {
                gboolean bInteresting = isComponentInteresting (pSubtask->pTask->pEngine, pComponent);

                if (bInteresting)
                {
                    Appointment *pAppointment = getAppointment (pSubtask->pClient, pSubtask->pCancellable, pComponent, pSubtask->pTask->pTimezone);
                    g_free (pAppointment->sColor);
                    pAppointment->sColor = g_strdup (pSubtask->sColor);
                    g_ptr_array_add (pSubtask->pTask->lAppointments, pAppointment);
                }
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

        return;
    }

    const gchar *sUid = g_ptr_array_index (pSubtask->lParentUids, pSubtask->nParentUidIndex);
    pSubtask->nParentUidIndex++;

    e_cal_client_get_objects_for_uid (pSubtask->pClient, sUid, pSubtask->pCancellable, fetchDetachedInstances, pSubtask);
}

static void onEventGeneratedListReady (gpointer pUserData)
{
    fetchDetachedInstances (NULL, NULL, pUserData);
}

static void reloadMyEmails (EdsEngine *self)
{
    GHashTable *dEmails = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    GList *lAccountIds = ag_manager_list (self->pPrivate->pAccountsManager);
    gboolean bChanged = FALSE;

    for (GList *lAccount = lAccountIds; lAccount != NULL; lAccount = lAccount->next)
    {
        AgAccount *pAccount = ag_manager_get_account (self->pPrivate->pAccountsManager, GPOINTER_TO_UINT (lAccount->data));

        if (pAccount != NULL)
        {
            const gchar *sAccountName = ag_account_get_display_name (pAccount);

            if (sAccountName != NULL)
            {
                g_hash_table_add (dEmails, g_strdup (sAccountName));
            }

            g_object_unref (pAccount);
        }
    }

    ag_manager_list_free (lAccountIds);
    guint nEmails = g_hash_table_size (dEmails);
    guint nMyEmails = g_hash_table_size (self->pPrivate->dMyEmails);

    if (nEmails != nMyEmails)
    {
        bChanged = TRUE;
    }
    else
    {
        GHashTableIter cIter;
        g_hash_table_iter_init (&cIter, dEmails);

        while (TRUE)
        {
            gpointer pKey = NULL;
            gboolean bIter = g_hash_table_iter_next (&cIter, &pKey, NULL);

            if (!bIter)
            {
                break;
            }

            gboolean bContains = g_hash_table_contains (self->pPrivate->dMyEmails, pKey);

            if (!bContains)
            {
                bChanged = TRUE;

                break;
            }
        }
    }

    if (bChanged)
    {
        g_hash_table_unref (self->pPrivate->dMyEmails);
        self->pPrivate->dMyEmails = dEmails;
        setDirtySoon (self);
    }
    else
    {
        g_hash_table_unref (dEmails);
    }
}

static void onAccountsChanged (AgManager *pManager G_GNUC_UNUSED, guint nAccountId G_GNUC_UNUSED, gpointer pUserData)
{
    reloadMyEmails (EDS_ENGINE (pUserData));
}

static void onViewObjectsChanged (ECalClientView *pView G_GNUC_UNUSED, gpointer pObjects G_GNUC_UNUSED, gpointer pUserData)
{
    g_debug ("EDS view objects changed");
    setDirtySoon (EDS_ENGINE (pUserData));
}

static void onClientViewReady (GObject *pClient, GAsyncResult *pResult, gpointer pUserData)
{
    EdsEngine *self = EDS_ENGINE (pUserData);
    GError *pError = NULL;
    ECalClientView *pView = NULL;
    gboolean bView = e_cal_client_get_view_finish (E_CAL_CLIENT (pClient), pResult, &pView, &pError);

    if (bView)
    {
        if (self->pPrivate->bShutdown)
        {
            g_clear_object (&pView);
        }
        else
        {
            ESource *pSource = e_client_get_source (E_CLIENT (pClient));
            e_cal_client_view_set_flags (pView, E_CAL_CLIENT_VIEW_FLAGS_NONE, NULL);
            e_cal_client_view_start (pView, &pError);
            g_hash_table_replace (self->pPrivate->dViews, g_object_ref (pSource), pView);
            g_signal_connect (pView, "objects-added", G_CALLBACK (onViewObjectsChanged), self);
            g_signal_connect (pView, "objects-modified", G_CALLBACK (onViewObjectsChanged), self);
            g_signal_connect (pView, "objects-removed", G_CALLBACK (onViewObjectsChanged), self);
            g_debug ("got a view for %s", e_cal_client_get_local_attachment_store (E_CAL_CLIENT (pClient)));
            g_debug ("view connected; calling set_dirty_soon()");
            setDirtySoon (self);
        }
    }
    else if (pError != NULL)
    {
        gboolean bCancelled = g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED);

        if (!bCancelled)
        {
            g_warning ("Cannot get View to EDS client: %s", pError->message);
        }
    }

    g_clear_error (&pError);
    g_object_unref (self);
}

static void onClientConnected (GObject *pSourceObject G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
{
    EdsEngine *self = EDS_ENGINE (pUserData);
    GError *pError = NULL;
    EClient *pClient = e_cal_client_connect_finish (pResult, &pError);

    if (pError != NULL)
    {
        gboolean bCancelled = g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED);

        if (!bCancelled)
        {
            g_warning ("Cannot connect to EDS source: %s", pError->message);
        }

        g_clear_error (&pError);
    }
    else if (pClient != NULL && !self->pPrivate->bShutdown)
    {
        ECalClient *pCalClient = E_CAL_CLIENT (pClient);
        ESource *pSource = e_client_get_source (pClient);
        ESource *pSourceRef = g_object_ref (pSource);
        g_hash_table_replace (self->pPrivate->dClients, pSourceRef, pCalClient);
        EdsEngine *pSelfRef = g_object_ref (self);
        e_cal_client_get_view (pCalClient, "#t", self->pPrivate->pCancellable, onClientViewReady, pSelfRef);
        g_debug ("client connected; calling set_dirty_soon()");
        setDirtySoon (self);
    }
    else
    {
        g_clear_object (&pClient);
    }

    g_object_unref (self);
}

static void disableSource (EdsEngine *self, ESource *pSource)
{
    ECalClientView *pView = g_hash_table_lookup (self->pPrivate->dViews, pSource);

    if (pView != NULL)
    {
        e_cal_client_view_stop (pView, NULL);
        guint nDisconnected = g_signal_handlers_disconnect_by_data (pView, self);
        g_warn_if_fail (nDisconnected == 3);
        g_hash_table_remove (self->pPrivate->dViews, pSource);
        setDirtySoon (self);
    }

    ECalClient *pClient = g_hash_table_lookup (self->pPrivate->dClients, pSource);

    if (pClient != NULL)
    {
        g_hash_table_remove (self->pPrivate->dClients, pSource);
        setDirtySoon (self);
    }
}

static void onSourceEnabled (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource, gpointer pUserData)
{
    EdsEngine *self = EDS_ENGINE (pUserData);
    gboolean bContains = g_hash_table_contains (self->pPrivate->dClients, pSource);

    if (self->pPrivate->bShutdown || bContains)
    {
        return;
    }

    ECalClientSourceType eSourceType = E_CAL_CLIENT_SOURCE_TYPE_EVENTS;
    gboolean bClientWanted = FALSE;
    gboolean bCalendar = e_source_has_extension (pSource, E_SOURCE_EXTENSION_CALENDAR);

    if (bCalendar)
    {
        eSourceType = E_CAL_CLIENT_SOURCE_TYPE_EVENTS;
        bClientWanted = TRUE;
    }
    else
    {
        gboolean bTasks = e_source_has_extension (pSource, E_SOURCE_EXTENSION_TASK_LIST);

        if (bTasks)
        {
            eSourceType = E_CAL_CLIENT_SOURCE_TYPE_TASKS;
            bClientWanted = TRUE;
        }
    }

    const gchar *sSourceUid = e_source_get_uid (pSource);

    if (bClientWanted)
    {
        g_debug ("%s connecting a client to source %s", G_STRFUNC, sSourceUid);
        EdsEngine *pSelfRef = g_object_ref (self);
        e_cal_client_connect (pSource, eSourceType, -1, self->pPrivate->pCancellable, onClientConnected, pSelfRef);
    }
    else
    {
        g_debug ("%s not using source %s -- no tasks/calendar", G_STRFUNC, sSourceUid);
    }
}

static void removeSource (EdsEngine *self, ESource *pSource)
{
    disableSource (self, pSource);
    gboolean bRemoved = g_hash_table_remove (self->pPrivate->dSources, pSource);

    if (bRemoved)
    {
        setDirtySoon (self);
    }
}

static void onSourceAdded (ESourceRegistry *pRegistry, ESource *pSource, gpointer pUserData)
{
    EdsEngine *self = EDS_ENGINE (pUserData);
    gboolean bContains = g_hash_table_contains (self->pPrivate->dSources, pSource);

    if (self->pPrivate->bShutdown || bContains)
    {
        return;
    }

    g_hash_table_add (self->pPrivate->dSources, g_object_ref (pSource));
    gboolean bEnabled = e_source_get_enabled (pSource);

    if (bEnabled)
    {
        onSourceEnabled (pRegistry, pSource, pUserData);
    }
}

static void onSourceDisabled (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource, gpointer pUserData)
{
    disableSource (EDS_ENGINE (pUserData), pSource);
}

static void onSourceRemoved (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource, gpointer pUserData)
{
    removeSource (EDS_ENGINE (pUserData), pSource);
}

static void onSourceChanged (ESourceRegistry *pRegistry G_GNUC_UNUSED, ESource *pSource G_GNUC_UNUSED, gpointer pUserData)
{
    g_debug ("source changed; calling set_dirty_soon()");
    setDirtySoon (EDS_ENGINE (pUserData));
}

static void addSourcesByExtension (EdsEngine *self, const gchar *extension)
{
    GList *lSources = e_source_registry_list_sources (self->pPrivate->pSourceRegistry, extension);

    for (GList *lSource = lSources; lSource != NULL; lSource = lSource->next)
    {
        onSourceAdded (self->pPrivate->pSourceRegistry, E_SOURCE (lSource->data), self);
    }

    g_list_free_full (lSources, g_object_unref);
}

static void onSourceRegistryReady (GObject *pSource G_GNUC_UNUSED, GAsyncResult *pResult, gpointer pUserData)
{
    EdsEngine *self = EDS_ENGINE (pUserData);
    GError *pError = NULL;
    ESourceRegistry *pRegistry = e_source_registry_new_finish (pResult, &pError);

    if (pError != NULL)
    {
        gboolean bCancelled = g_error_matches (pError, G_IO_ERROR, G_IO_ERROR_CANCELLED);

        if (!bCancelled)
        {
            g_warning ("Cannot show EDS appointments: %s", pError->message);
        }

        g_clear_error (&pError);
    }
    else if (pRegistry != NULL && !self->pPrivate->bShutdown)
    {
        self->pPrivate->pSourceRegistry = pRegistry;
        g_signal_connect (pRegistry, "source-added", G_CALLBACK (onSourceAdded), self);
        g_signal_connect (pRegistry, "source-removed", G_CALLBACK (onSourceRemoved), self);
        g_signal_connect (pRegistry, "source-changed", G_CALLBACK (onSourceChanged), self);
        g_signal_connect (pRegistry, "source-disabled", G_CALLBACK (onSourceDisabled), self);
        g_signal_connect (pRegistry, "source-enabled", G_CALLBACK (onSourceEnabled), self);

        addSourcesByExtension (self, E_SOURCE_EXTENSION_CALENDAR);
        addSourcesByExtension (self, E_SOURCE_EXTENSION_TASK_LIST);
    }
    else
    {
        g_clear_object (&pRegistry);
    }

    g_object_unref (self);
}

static void edsEngine_dispose (GObject *pObject)
{
    EdsEngine *self = EDS_ENGINE (pObject);

    edsEngineShutdown (self);
    g_clear_object (&self->pPrivate->pSourceRegistry);
    g_clear_object (&self->pPrivate->pAccountsManager);
    g_clear_object (&self->pPrivate->pCancellable);

    G_OBJECT_CLASS (edsEngine_parent_class)->dispose (pObject);
}

static void edsEngine_finalize (GObject *pObject)
{
    EdsEngine *self = EDS_ENGINE (pObject);

    g_clear_pointer (&self->pPrivate->dSources, g_hash_table_unref);
    g_clear_pointer (&self->pPrivate->dClients, g_hash_table_unref);
    g_clear_pointer (&self->pPrivate->dViews, g_hash_table_unref);
    g_clear_pointer (&self->pPrivate->dMyEmails, g_hash_table_unref);

    G_OBJECT_CLASS (edsEngine_parent_class)->finalize (pObject);
}

static void edsEngine_constructed (GObject *pObject)
{
    EdsEngine *self = EDS_ENGINE (pObject);

    G_OBJECT_CLASS (edsEngine_parent_class)->constructed (pObject);

    self->pPrivate->pAccountsManager = ag_manager_new ();
    reloadMyEmails (self);
    g_signal_connect (self->pPrivate->pAccountsManager, "account-created", G_CALLBACK (onAccountsChanged), self);
    g_signal_connect (self->pPrivate->pAccountsManager, "account-deleted", G_CALLBACK (onAccountsChanged), self);
    g_signal_connect (self->pPrivate->pAccountsManager, "account-updated", G_CALLBACK (onAccountsChanged), self);

    self->pPrivate->pCancellable = g_cancellable_new ();
    EdsEngine *pSelfRef = g_object_ref (self);
    e_source_registry_new (self->pPrivate->pCancellable, onSourceRegistryReady, pSelfRef);
}

static void edsEngine_class_init (EdsEngineClass *pClass)
{
    GObjectClass *pObjectClass = G_OBJECT_CLASS (pClass);

    pObjectClass->constructed = edsEngine_constructed;
    pObjectClass->dispose = edsEngine_dispose;
    pObjectClass->finalize = edsEngine_finalize;

    m_lSignals[SIGNAL_CHANGED] = g_signal_new ("changed", G_TYPE_FROM_CLASS (pClass), G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void edsEngine_init (EdsEngine *self)
{
    self->pPrivate = edsEngine_get_instance_private (self);
    self->pPrivate->dSources = g_hash_table_new_full (g_direct_hash, g_direct_equal, g_object_unref, NULL);
    self->pPrivate->dClients = g_hash_table_new_full (g_direct_hash, g_direct_equal, g_object_unref, g_object_unref);
    self->pPrivate->dViews = g_hash_table_new_full (g_direct_hash, g_direct_equal, g_object_unref, g_object_unref);
    self->pPrivate->dMyEmails = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
}

EdsEngine* edsEngine_new (void)
{
    return g_object_new (EDS_ENGINE_TYPE, NULL);
}

void edsEngineShutdown (EdsEngine *self)
{
    g_return_if_fail (IS_EDS_ENGINE (self));

    if (self->pPrivate->bShutdown)
    {
        return;
    }

    self->pPrivate->bShutdown = TRUE;

    if (self->pPrivate->pCancellable != NULL)
    {
        g_cancellable_cancel (self->pPrivate->pCancellable);
    }

    if (self->pPrivate->nRebuildTag != 0)
    {
        g_source_remove (self->pPrivate->nRebuildTag);
        self->pPrivate->nRebuildTag = 0;
        self->pPrivate->tRebuildDeadline = 0;
    }

    if (self->pPrivate->pSourceRegistry != NULL)
    {
        g_signal_handlers_disconnect_by_data (self->pPrivate->pSourceRegistry, self);
    }

    if (self->pPrivate->pAccountsManager != NULL)
    {
        g_signal_handlers_disconnect_by_data (self->pPrivate->pAccountsManager, self);
    }

    while (TRUE)
    {
        guint nSources = g_hash_table_size (self->pPrivate->dSources);

        if (nSources)
        {
            GHashTableIter cIter;
            g_hash_table_iter_init (&cIter, self->pPrivate->dSources);

            gpointer pSource = NULL;
            gboolean bNext = g_hash_table_iter_next (&cIter, &pSource, NULL);

            if (!bNext)
            {
                break;
            }

            removeSource (self, E_SOURCE (pSource));
        }
        else
        {
            break;
        }
    }
}

void edsEngineGetAppointments (EdsEngine *self, GDateTime *pBegin, GDateTime *pEnd, DatetimeTimezone *pTimezoneProvider, EdsEngineAppointmentsReadyFunc pCallback, gpointer pUserData)
{
    g_return_if_fail (IS_EDS_ENGINE (self));
    g_return_if_fail (pBegin != NULL);
    g_return_if_fail (pEnd != NULL);
    g_return_if_fail (DATETIME_IS_TIMEZONE (pTimezoneProvider));
    g_return_if_fail (pCallback != NULL);

    gchar *sTimezone = NULL;
    g_object_get (pTimezoneProvider, "timezone", &sTimezone, NULL);
    ICalTimezone *pDefaultTimezone = NULL;
    GTimeZone *pTimezone = timezoneFromName (sTimezone, NULL, NULL, &pDefaultTimezone);
    g_free (sTimezone);

    if (pTimezone == NULL)
    {
        pTimezone = g_time_zone_new_local ();
    }

    gchar *sBegin = datetimeFormat (pBegin, "%F %T");
    gchar *sEnd = datetimeFormat (pEnd, "%F %T");
    g_debug ("getting all appointments from [%s ... %s]", sBegin, sEnd);
    g_free (sBegin);
    g_free (sEnd);

    const gchar *sIdentifier = i_cal_timezone_get_display_name (pDefaultTimezone);
    g_debug ("default_timezone is %s", pDefaultTimezone != NULL ? sIdentifier : "null");

    AppointmentTask *pTask = g_new0 (AppointmentTask, 1);
    pTask->nRefCount = 1;
    pTask->pEngine = g_object_ref (self);
    pTask->pDefaultTimezone = pDefaultTimezone;
    pTask->pTimezone = pTimezone;
    pTask->pBegin = g_date_time_ref (pBegin);
    pTask->pEnd = g_date_time_ref (pEnd);
    pTask->lAppointments = g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);
    pTask->pCallback = pCallback;
    pTask->pUserData = pUserData;

    if (!self->pPrivate->bShutdown)
    {
        GHashTableIter cIter = {0};
        g_hash_table_iter_init (&cIter, self->pPrivate->dClients);

        while (TRUE)
        {
            gpointer pKey = NULL;
            gpointer pValue = NULL;
            gboolean bNext = g_hash_table_iter_next (&cIter, &pKey, &pValue);

            if (!bNext)
            {
                break;
            }

            if (pDefaultTimezone != NULL)
            {
                e_cal_client_set_default_timezone (E_CAL_CLIENT (pValue), pDefaultTimezone);
            }

            g_debug ("calling e_cal_client_generate_instances for %p", (void *) E_CAL_CLIENT (pValue));

            const gchar *sExtension = NULL;
            gboolean bCalendar = e_source_has_extension (E_SOURCE (pKey), E_SOURCE_EXTENSION_CALENDAR);
            gboolean bTasks = e_source_has_extension (E_SOURCE (pKey), E_SOURCE_EXTENSION_TASK_LIST);

            if (bCalendar)
            {
                sExtension = E_SOURCE_EXTENSION_CALENDAR;
            }
            else if (bTasks)
            {
                sExtension = E_SOURCE_EXTENSION_TASK_LIST;
            }

            if (sExtension == NULL)
            {
                continue;
            }

            ESourceSelectable *pSelectable = E_SOURCE_SELECTABLE (e_source_get_extension (E_SOURCE (pKey), sExtension));
            gboolean bSelected =e_source_selectable_get_selected (pSelectable);

            if (!bSelected)
            {
                continue;
            }

            const gchar *sColor = e_source_selectable_get_color (pSelectable);
            ClientSubtask *pSubtask = g_new0 (ClientSubtask, 1);

            g_atomic_int_inc (&pTask->nRefCount);
            pSubtask->pTask = pTask;
            pSubtask->pClient = g_object_ref (E_CAL_CLIENT (pValue));
            pSubtask->pCancellable = g_object_ref (self->pPrivate->pCancellable);
            pSubtask->sColor = g_strdup (sColor);
            pSubtask->lParentUids = g_ptr_array_new_with_free_func (g_free);
            pSubtask->dParentUids = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
            gint64 nBegin = datetimeToUnix (pBegin);
            gint64 nEnd = datetimeToUnix (pEnd);
            e_cal_client_generate_instances (E_CAL_CLIENT (pValue), nBegin, nEnd, self->pPrivate->pCancellable, onEventGenerated, pSubtask, onEventGeneratedListReady);
        }
    }

    appointmentTaskUnref (pTask);
}
