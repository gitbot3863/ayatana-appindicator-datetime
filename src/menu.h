#ifndef INDICATOR_DATETIME_MENU_H
#define INDICATOR_DATETIME_MENU_H

#include "appointment.h"
#include "formatter.h"
#include "locations.h"

#include <gio/gio.h>

G_BEGIN_DECLS

typedef enum
{
    DATETIME_MENU_SECTION_CALENDAR,
    DATETIME_MENU_SECTION_APPOINTMENTS,
    DATETIME_MENU_SECTION_LOCATIONS,
    DATETIME_MENU_SECTION_SETTINGS,
    DATETIME_MENU_SECTION_COUNT
}
DatetimeMenuSection;

typedef struct _DatetimeMenu DatetimeMenu;


typedef struct
{
    /* Date/time callbacks return owned references. Appointment and location
       callbacks return owned arrays whose elements use the corresponding free
       functions appointmentFree() and datetime_location_free(). */
    GDateTime *(*get_now) (gpointer pUserData);
    GDateTime *(*getCalendarMonth) (gpointer pUserData);
    GPtrArray *(*getUpcomingAppointments) (gpointer pUserData);
    GPtrArray *(*get_locations) (gpointer pUserData);
    gboolean (*has_calendar_app) (gpointer pUserData);
}
DatetimeMenuCallbacks;

typedef struct
{
    GObjectClass cParent;
}
DatetimeMenuClass;

GType datetimeMenu_get_type (void) G_GNUC_CONST;
#define DATETIME_TYPE_MENU (datetimeMenu_get_type ())
#define DATETIME_MENU(obj) (G_TYPE_CHECK_INSTANCE_CAST ((obj), DATETIME_TYPE_MENU, DatetimeMenu))
#define DATETIME_IS_MENU(obj) (G_TYPE_CHECK_INSTANCE_TYPE ((obj), DATETIME_TYPE_MENU))

/* callback_data must remain valid until the menu is finalized; its destroy
   callback is optional. */
DatetimeMenu* datetime_menu_new (gboolean bGreeter, DatetimeFormatter *pFormatter, const DatetimeMenuCallbacks *pCallbacks, gpointer pCallbackData, GDestroyNotify pCallbackDataDestroy);
/* Returns a borrowed reference to the menu model. */
GMenuModel* datetime_menu_get_model (DatetimeMenu *pMenu);
void datetime_menu_update_clock_date (DatetimeMenu *pMenu);
void datetime_menu_update_upcoming (DatetimeMenu *pMenu);
void datetime_menu_update_locations (DatetimeMenu *pMenu);
/* Returns a new array with copied appointments. */
GPtrArray* datetime_menu_get_display_appointments (const GPtrArray *lAppointments, GDateTime *pNow, guint nMaxItems);
G_END_DECLS

#endif // INDICATOR_DATETIME_MENU_H
