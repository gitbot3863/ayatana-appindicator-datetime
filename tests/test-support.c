#include "test-support.h"

#include <locale.h>

static gboolean test_timeout_quit (gpointer pUserData)
{
    g_main_loop_quit ((GMainLoop *) pUserData);

    return G_SOURCE_REMOVE;
}

typedef struct
{
    GMainLoop *loop;
    gboolean (*condition) (gpointer pUserData);
    gpointer pUserData;
    gboolean pResult;
}
WaitCondition;

static gboolean test_check_condition (gpointer pUserData)
{
    WaitCondition *wait = pUserData;

    if (!wait->condition (wait->pUserData))
        return G_SOURCE_CONTINUE;

    wait->pResult = TRUE;
    g_main_loop_quit (wait->loop);

    return G_SOURCE_REMOVE;
}

typedef struct
{
    GMainLoop *loop;
    gboolean appeared;
}
NameWatch;

static void test_name_appeared (GDBusConnection *pConnection G_GNUC_UNUSED, const gchar *name G_GNUC_UNUSED, const gchar *sNameOwner, gpointer pUserData)
{
    NameWatch *watch = pUserData;

    if (sNameOwner != NULL)
    {
        watch->appeared = TRUE;
        g_main_loop_quit (watch->loop);
    }
}

void test_environment_init (void)
{
    setlocale (LC_ALL, "C.UTF-8");
    g_setenv ("GSETTINGS_SCHEMA_DIR", SCHEMA_DIR, TRUE);
    g_setenv ("GSETTINGS_BACKEND", "memory", TRUE);
    g_unsetenv ("DISPLAY");
    g_log_set_fatal_mask (G_LOG_DOMAIN, G_LOG_LEVEL_WARNING);
}

void test_bus_start (TestBus *bus, gboolean add_system_service_dirs)
{
    g_return_if_fail (bus != NULL);

    bus->test_bus = g_test_dbus_new (G_TEST_DBUS_NONE);

    if (add_system_service_dirs)
    {
        const gchar * const *system_data_dirs = g_get_system_data_dirs ();

        for (guint index = 0; system_data_dirs[index] != NULL; index++)
        {
            gchar *service_dir = g_build_filename (system_data_dirs[index], "dbus-1", "services", NULL);

            if (g_file_test (service_dir, G_FILE_TEST_IS_DIR))
                g_test_dbus_add_service_dir (bus->test_bus, service_dir);

            g_free (service_dir);
        }
    }

    g_test_dbus_up (bus->test_bus);

    const gchar *address = g_test_dbus_get_bus_address (bus->test_bus);
    g_setenv ("DBUS_SYSTEM_BUS_ADDRESS", address, TRUE);
    g_setenv ("DBUS_SESSION_BUS_ADDRESS", address, TRUE);

    GError *pError = NULL;
    bus->session_bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, &pError);
    g_assert_no_error (pError);
    g_assert_nonnull (bus->session_bus);
    g_dbus_connection_set_exit_on_close (bus->session_bus, FALSE);

    bus->system_bus = g_bus_get_sync (G_BUS_TYPE_SYSTEM, NULL, &pError);
    g_assert_no_error (pError);
    g_assert_nonnull (bus->system_bus);
    g_dbus_connection_set_exit_on_close (bus->system_bus, FALSE);
}

void test_bus_stop (TestBus *bus)
{
    g_return_if_fail (bus != NULL);

    if (bus->session_bus != NULL)
    {
        if (!g_dbus_connection_is_closed (bus->session_bus))
            g_dbus_connection_close_sync (bus->session_bus, NULL, NULL);
        g_clear_object (&bus->session_bus);
    }

    if (bus->system_bus != NULL)
    {
        if (!g_dbus_connection_is_closed (bus->system_bus))
            g_dbus_connection_close_sync (bus->system_bus, NULL, NULL);
        g_clear_object (&bus->system_bus);
    }

    if (bus->test_bus != NULL)
    {
        g_test_dbus_down (bus->test_bus);
        g_clear_object (&bus->test_bus);
    }

    g_unsetenv ("DBUS_SYSTEM_BUS_ADDRESS");
}

void test_wait_msec (guint milliseconds)
{
    GMainLoop *loop = g_main_loop_new (NULL, FALSE);
    guint timeout_id = g_timeout_add (milliseconds, test_timeout_quit, loop);
    g_main_loop_run (loop);

    if (g_main_context_find_source_by_id (NULL, timeout_id) != NULL)
        g_source_remove (timeout_id);
    g_main_loop_unref (loop);
}

gboolean test_wait_until (GMainLoop *loop, gboolean (*condition) (gpointer pUserData), gpointer pUserData, guint timeout_msec)
{
    g_return_val_if_fail (loop != NULL, FALSE);
    g_return_val_if_fail (condition != NULL, FALSE);

    WaitCondition wait = { loop, condition, pUserData, FALSE };
    guint check_id = g_timeout_add (20, test_check_condition, &wait);
    guint timeout_id = g_timeout_add (timeout_msec, test_timeout_quit, loop);

    test_check_condition (&wait);

    if (!wait.pResult)
        g_main_loop_run (loop);

    if (g_main_context_find_source_by_id (NULL, check_id) != NULL)
        g_source_remove (check_id);

    if (g_main_context_find_source_by_id (NULL, timeout_id) != NULL)
        g_source_remove (timeout_id);

    return wait.pResult;
}

gboolean test_wait_for_name (GDBusConnection *pConnection, const gchar *name, guint timeout_msec)
{
    g_return_val_if_fail (G_IS_DBUS_CONNECTION (pConnection), FALSE);
    g_return_val_if_fail (name != NULL, FALSE);

    GMainLoop *loop = g_main_loop_new (NULL, FALSE);
    NameWatch watch = { loop, FALSE };
    guint watcher_id = g_bus_watch_name_on_connection (pConnection,
                                                        name,
                                                        G_BUS_NAME_WATCHER_FLAGS_NONE,
                                                        test_name_appeared,
                                                        NULL,
                                                        &watch,
                                                        NULL);
    guint timeout_id = g_timeout_add (timeout_msec, test_timeout_quit, loop);

    g_main_loop_run (loop);

    if (g_main_context_find_source_by_id (NULL, timeout_id) != NULL)
        g_source_remove (timeout_id);
    g_bus_unwatch_name (watcher_id);
    g_main_loop_unref (loop);

    return watch.appeared;
}
