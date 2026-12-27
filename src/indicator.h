#pragma once

#include <ayatana-appindicator.h>

G_BEGIN_DECLS

#define INDICATOR_DATETIME_TYPE (indicatorDatetime_get_type ())
#define INDICATOR_DATETIME(pObject) (G_TYPE_CHECK_INSTANCE_CAST ((pObject), INDICATOR_DATETIME_TYPE, IndicatorDatetime))
#define IS_INDICATOR_DATETIME(pObject) (G_TYPE_CHECK_INSTANCE_TYPE ((pObject), INDICATOR_DATETIME_TYPE))

typedef struct _IndicatorDatetimePrivate IndicatorDatetimePrivate;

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
IndicatorDatetime* indicator_datetime_new (void);
G_END_DECLS
