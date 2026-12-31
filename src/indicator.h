#pragma once

#include <ayatana-appindicator.h>
#include "settings.h"
#include "timezone.h"
#include "clock.h"
#include "locations.h"
#include "engine-eds.h"
#include "planner.h"
#include "actions.h"
#include "formatter.h"
#include "menu.h"

G_BEGIN_DECLS

#define INDICATOR_DATETIME_TYPE (indicatorDatetime_get_type ())
#define INDICATOR_DATETIME(pObject) (G_TYPE_CHECK_INSTANCE_CAST ((pObject), INDICATOR_DATETIME_TYPE, IndicatorDatetime))

typedef struct
{
    AppIndicator *pIndicator;
    Settings *pSettings;
    DatetimeTimezone *pTimezone;
    Clock *pClock;
    Locations *pLocations;
    EdsEngine *pEngine;
    DatetimeRangePlanner *pCalendarPlanner;
    DatetimeRangePlanner *pUpcomingPlanner;
    GDateTime *pCalendarMonth;
    Actions *pActions;
    Formatter *pFormatter;
    DatetimeMenu *pMenu;
    gboolean bGreeter;
} IndicatorDatetimePrivate;

typedef struct
{
    GObject cParent;
    IndicatorDatetimePrivate *pPrivate;
} IndicatorDatetime;

typedef struct
{
    GObjectClass cParent;
} IndicatorDatetimeClass;

GType indicatorDatetime_get_type (void) G_GNUC_CONST;
IndicatorDatetime* indicatorDatetime_new (void);

G_END_DECLS
