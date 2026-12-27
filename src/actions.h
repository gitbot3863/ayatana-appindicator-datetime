#pragma once

#include "appointment.h"
#include "settings.h"

G_BEGIN_DECLS

#define ACTIONS_TYPE (actions_get_type ())
#define ACTIONS(pObject) (G_TYPE_CHECK_INSTANCE_CAST ((pObject), ACTIONS_TYPE, Actions))
#define IS_ACTIONS(pObject) (G_TYPE_CHECK_INSTANCE_TYPE ((pObject), ACTIONS_TYPE))

typedef struct
{
    GDateTime *(*getLocalTime) (gpointer pUserData);
    GDateTime *(*getCalendarMonth) (gpointer pUserData);
    GPtrArray *(*getCalendarAppointments) (gpointer pUserData);
    GPtrArray *(*getUpcomingAppointments) (gpointer pUserData);
    void (*setCalendarDate) (gpointer pUserData, GDateTime *pDate, gboolean bUpdateCalendar);
    void (*openAppointment) (gpointer pUserData, const Appointment *pAppointment, GDateTime *pDate);
    void (*openCalendarApp) (gpointer pUserData, GDateTime *pDate);
    void (*openSettingsApp) (gpointer pUserData);
    void (*setLocation) (gpointer pUserData, const gchar *sTimezone);
}
ActionsCallbacks;

typedef struct
{
    Settings *pSettings;
    GSimpleActionGroup *pActions;
    ActionsCallbacks cCallbacks;
    gpointer pUserData;
    GDestroyNotify pUserDataDestroy;
    gulong nShowWeekNumbersNotifyId;
}
ActionsPrivate;

typedef struct
{
    GObject cParent;
    ActionsPrivate *pPrivate;
} Actions;

typedef struct
{
    GObjectClass cParent;
}
ActionsClass;

GType actions_get_type (void) G_GNUC_CONST;
Actions* actions_new (Settings *pSettings, const ActionsCallbacks *pCallbacks, gpointer pUserData, GDestroyNotify pUserDataDestroy);
GActionGroup* actionsGetActionGroup (Actions *pActions);
void actionsUpdateCalendarState (Actions *pActions);
gboolean actionsHasCalendarApp (void);
gchar* actionsOpenCalendarApp (GDateTime *pDate);
gchar* actionsOpenSettingsApp (void);
void actionsSetLocation (const gchar *sTimezone);

G_END_DECLS
