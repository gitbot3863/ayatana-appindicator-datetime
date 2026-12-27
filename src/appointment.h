#pragma once

#include <glib.h>

G_BEGIN_DECLS

typedef struct
{
    gchar *sUid;
    gchar *sColor;
    gchar *sSummary;
    GDateTime *pBegin;
    GDateTime *pEnd;
}
Appointment;

Appointment* appointmentNew (const gchar *sUid, const gchar *sColor, const gchar *sSummary, GDateTime *pBegin, GDateTime *pEnd);
Appointment* appointmentCopy (const Appointment *pAppointment);
void appointmentFree (Appointment *pAppointment);
gboolean appointmentEqual (const Appointment *pFirst, const Appointment *pSecond);

G_END_DECLS
