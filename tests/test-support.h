#ifndef AYATANA_INDICATOR_DATETIME_TEST_SUPPORT_H
#define AYATANA_INDICATOR_DATETIME_TEST_SUPPORT_H

#include <gio/gio.h>
#include <glib.h>

G_BEGIN_DECLS

typedef struct
{
    GTestDBus *test_bus;
    GDBusConnection *session_bus;
    GDBusConnection *system_bus;
}
TestBus;

void test_environment_init (void);
void test_bus_start (TestBus *bus, gboolean add_system_service_dirs);
void test_bus_stop (TestBus *bus);
void test_wait_msec (guint milliseconds);
gboolean test_wait_until (GMainLoop *loop, gboolean (*condition) (gpointer), gpointer user_data, guint timeout_msec);
gboolean test_wait_for_name (GDBusConnection *connection, const gchar *name, guint timeout_msec);

G_END_DECLS

#endif
