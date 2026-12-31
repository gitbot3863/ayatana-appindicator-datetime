#pragma once

#include "clock.h"
#include "settings.h"

G_BEGIN_DECLS

#define FORMATTER_TYPE (formatter_get_type ())
#define FORMATTER(pObject) (G_TYPE_CHECK_INSTANCE_CAST ((pObject), FORMATTER_TYPE, Formatter))
#define IS_FORMATTER(pObject) (G_TYPE_CHECK_INSTANCE_TYPE ((pObject), FORMATTER_TYPE))

typedef GDateTime *(*FormatterGetNow) (gpointer pUserData);

typedef struct
{
    Settings *pSettings;
    Clock *pClock;
    gulong nClockMinuteChangedId;
    gulong nSettingsNotifyIds[6];
    FormatterGetNow pGetNow;
    gpointer pUserData;
    gchar *sHeaderFormat;
    gchar *sHeader;
    guint nHeaderTimerId;
    guint nRelativeTimerId;
}
FormatterPrivate;

typedef struct
{
    GObject cParent;
    FormatterPrivate *pPrivate;
} Formatter;

typedef struct
{
    GObjectClass cParent;
}
FormatterClass;

GType formatter_get_type (void) G_GNUC_CONST;
Formatter* formatter_new (Clock *pClock, Settings *pSettings);
Formatter* formatterNewWithCallback (Settings *pSettings, FormatterGetNow pGetNow, gpointer pUserData);
gchar* formatterGetRelativeFormat (Formatter *self, GDateTime *pThenBegin, GDateTime *pThenEnd);

G_END_DECLS
