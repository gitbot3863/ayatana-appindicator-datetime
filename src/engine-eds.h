#pragma once

#include <libaccounts-glib.h>
#include <libaccounts-glib/ag-account.h>
#include <libedataserver/libedataserver.h>
#include "appointment.h"
#include "timezone.h"

G_BEGIN_DECLS

#define EDS_ENGINE_TYPE (edsEngine_get_type ())
#define EDS_ENGINE(pObject) (G_TYPE_CHECK_INSTANCE_CAST ((pObject), EDS_ENGINE_TYPE, EdsEngine))
#define IS_EDS_ENGINE(pObject) (G_TYPE_CHECK_INSTANCE_TYPE ((pObject), EDS_ENGINE_TYPE))

typedef void (*EdsEngineAppointmentsReadyFunc) (GPtrArray *lAppointments, gpointer pUserData);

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
EdsEnginePrivate;

typedef struct
{
    GObject cParent;
    EdsEnginePrivate *pPrivate;
} EdsEngine;

typedef struct
{
    GObjectClass cParent;
}
EdsEngineClass;

GType edsEngine_get_type (void) G_GNUC_CONST;
EdsEngine* edsEngine_new (void);
void edsEngineShutdown (EdsEngine *pEngine);
void edsEngineGetAppointments (EdsEngine *pEngine, GDateTime *pBegin, GDateTime *pEnd, DatetimeTimezone *pTimezoneProvider, EdsEngineAppointmentsReadyFunc pCallback, gpointer pUserData);

G_END_DECLS
