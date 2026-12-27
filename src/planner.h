#ifndef INDICATOR_DATETIME_PLANNER_H
#define INDICATOR_DATETIME_PLANNER_H

#include "timezone.h"

#include <glib-object.h>

G_BEGIN_DECLS

typedef struct _DatetimeRangePlanner DatetimeRangePlanner;
typedef struct
{
    GObjectClass cParent;
}
DatetimeRangePlannerClass;

/* The completion callback takes ownership of the appointment array. */
typedef void (*DatetimePlannerAppointmentsReadyFunc) (GPtrArray *lAppointments, gpointer pUserData);
typedef void (*DatetimePlannerFetchFunc) (gpointer pEngine, GDateTime *pBegin, GDateTime *pEnd, DatetimePlannerAppointmentsReadyFunc pCallback, gpointer pUserData);
GType datetime_range_planner_get_type (void) G_GNUC_CONST;
#define DATETIME_TYPE_RANGE_PLANNER (datetime_range_planner_get_type ())
#define DATETIME_RANGE_PLANNER(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), DATETIME_TYPE_RANGE_PLANNER, DatetimeRangePlanner))
#define DATETIME_IS_RANGE_PLANNER(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), DATETIME_TYPE_RANGE_PLANNER))

DatetimeRangePlanner* datetime_range_planner_new (DatetimeTimezone *pTimezone, DatetimePlannerFetchFunc pFetchFunc, gpointer pEngine, GDestroyNotify pEngineDestroy);
void datetime_range_planner_set_range (DatetimeRangePlanner *pPlanner, GDateTime *pBegin, GDateTime *pEnd);
void datetime_range_planner_schedule_rebuild (DatetimeRangePlanner *pPlanner);
/* Returns a borrowed array. Its contents remain valid until the next completed fetch. */
const GPtrArray* datetime_range_planner_get_appointments (DatetimeRangePlanner *pPlanner);
G_END_DECLS

#endif // INDICATOR_DATETIME_PLANNER_H
