#ifndef INDICATOR_DATETIME_ENGINE_EDS_H
#define INDICATOR_DATETIME_ENGINE_EDS_H

#include "appointment.h"
#include "timezone.h"

#include <gio/gio.h>

G_BEGIN_DECLS

typedef struct _DatetimeEdsEngine DatetimeEdsEngine;
typedef struct
{
    GObjectClass cParent;
}
DatetimeEdsEngineClass;

/* The completion callback takes ownership of the appointment array. */
typedef void (*DatetimeEngineAppointmentsReadyFunc) (GPtrArray *lAppointments, gpointer pUserData);
GType datetime_eds_engine_get_type (void) G_GNUC_CONST;
#define DATETIME_TYPE_EDS_ENGINE (datetime_eds_engine_get_type ())
#define DATETIME_EDS_ENGINE(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), DATETIME_TYPE_EDS_ENGINE, DatetimeEdsEngine))
#define DATETIME_IS_EDS_ENGINE(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), DATETIME_TYPE_EDS_ENGINE))

DatetimeEdsEngine* datetime_eds_engine_new (void);
void datetime_eds_engine_shutdown (DatetimeEdsEngine *pEngine);
/* The engine emits "changed" when its calendar sources or account data change. */
/* The callback is invoked once and takes ownership of the appointment array. */
void datetime_eds_engine_get_appointments (DatetimeEdsEngine *pEngine, GDateTime *pBegin, GDateTime *pEnd, DatetimeTimezone *pTimezoneProvider, DatetimeEngineAppointmentsReadyFunc pCallback, gpointer pUserData);
G_END_DECLS

#endif // INDICATOR_DATETIME_ENGINE_EDS_H
