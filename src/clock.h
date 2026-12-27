#pragma once

#include "timezone.h"

G_BEGIN_DECLS

#define CLOCK_TYPE (clock_get_type ())
#define CLOCK(pObject) (G_TYPE_CHECK_INSTANCE_CAST ((pObject), CLOCK_TYPE, Clock))
#define IS_CLOCK(pObject) (G_TYPE_CHECK_INSTANCE_TYPE ((pObject), CLOCK_TYPE))

typedef struct
{
    GTimeZone *pTimezone;
    GDateTime *pPreviousDateTime;
    DatetimeTimezone *pTimezoneProvider;
    gulong nTimezoneNotifyId;
    gint nTimerFd;
    guint nTimerSourceId;
    GCancellable *pCancellable;
    guint nLogin1WatchId;
    GDBusConnection *pLogin1Connection;
    guint nLogin1SubscriptionId;
}
ClockPrivate;

typedef struct
{
    GObject cParent;
    ClockPrivate *pPrivate;
} Clock;

typedef struct
{
    GObjectClass cParent;
}
ClockClass;

GType clock_get_type (void) G_GNUC_CONST;
Clock* clock_new (DatetimeTimezone *pTimezone);
GDateTime* clockGetLocaltime (Clock *pClock);

G_END_DECLS
