#include "appointment.h"

Appointment* appointmentNew (const gchar *sUid, const gchar *sColor, const gchar *sSummary, GDateTime *pBegin, GDateTime *pEnd)
{
    Appointment *pAppointment = g_new0 (Appointment, 1);

    pAppointment->sUid = g_strdup (sUid);
    pAppointment->sColor = g_strdup (sColor);
    pAppointment->sSummary = g_strdup (sSummary);
    pAppointment->pBegin = NULL;
    pAppointment->pEnd = NULL;

    if (pBegin != NULL)
    {
        pAppointment->pBegin = g_date_time_ref (pBegin);
    }

    if (pEnd != NULL)
    {
        pAppointment->pEnd = g_date_time_ref (pEnd);
    }

    return pAppointment;
}

Appointment* appointmentCopy (const Appointment *pAppointment)
{
    g_return_val_if_fail (pAppointment != NULL, NULL);

    Appointment *pCopy = appointmentNew (pAppointment->sUid, pAppointment->sColor, pAppointment->sSummary, pAppointment->pBegin, pAppointment->pEnd);

    return pCopy;
}

void appointmentFree (Appointment *pAppointment)
{
    if (pAppointment == NULL)
    {
        return;
    }

    g_clear_pointer (&pAppointment->sUid, g_free);
    g_clear_pointer (&pAppointment->sColor, g_free);
    g_clear_pointer (&pAppointment->sSummary, g_free);
    g_clear_pointer (&pAppointment->pBegin, g_date_time_unref);
    g_clear_pointer (&pAppointment->pEnd, g_date_time_unref);
    g_free (pAppointment);
}

gboolean appointmentEqual (const Appointment *pFirst, const Appointment *pSecond)
{
    if (pFirst == pSecond)
    {
        return TRUE;
    }

    if (pFirst == NULL || pSecond == NULL)
    {
        return FALSE;
    }

    gint nUidComp = g_strcmp0 (pFirst->sUid, pSecond->sUid);
    gint nColorComp = g_strcmp0 (pFirst->sColor, pSecond->sColor);
    gint nSummaryComp = g_strcmp0 (pFirst->sSummary, pSecond->sSummary);
    gint nDateTimeBeginComp = 1;

    if (pFirst->pBegin != NULL && pSecond->pBegin != NULL)
    {
        nDateTimeBeginComp = g_date_time_compare (pFirst->pBegin, pSecond->pBegin);
    }

    gint nDateTimeEndComp = 1;

    if (pFirst->pEnd != NULL && pSecond->pEnd != NULL)
    {
        nDateTimeEndComp = g_date_time_compare (pFirst->pEnd, pSecond->pEnd);
    }

    return nUidComp == 0 && nColorComp == 0 && nSummaryComp == 0 && (pFirst->pBegin == pSecond->pBegin || nDateTimeBeginComp == 0) && (pFirst->pEnd == pSecond->pEnd || nDateTimeEndComp == 0);
}
