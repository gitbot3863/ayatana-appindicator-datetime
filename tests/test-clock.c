#include "test-support.h"

#include "clock.h"
#include "timezone.h"

#include <stdlib.h>

static TestBus g_clock_test_bus;

typedef struct
{
    gboolean received;
    guint count;
}
ClockSignal;

static void clock_on_minute_changed (Clock *pClock G_GNUC_UNUSED, gpointer pUserData)
{
    ClockSignal *signal = pUserData;
    signal->received = TRUE;
    signal->count++;
}

static void clock_assert_timezone (Clock *pClock, const gchar *timezone_id)
{
    GTimeZone *pTimezone = g_time_zone_new_identifier (timezone_id);
    GDateTime *expected = NULL;
    GDateTime *actual = clockGetLocaltime (pClock);

    g_assert_nonnull (pTimezone);
    expected = g_date_time_new_now (pTimezone);

    g_assert_cmpint (g_date_time_get_utc_offset (actual), ==, g_date_time_get_utc_offset (expected));
    g_assert_cmpint (ABS (g_date_time_difference (actual, expected)), <=, G_USEC_PER_SEC);

    g_date_time_unref (actual);
    g_date_time_unref (expected);
    g_time_zone_unref (pTimezone);
}

static void test_clock_can_be_created (void)
{
    DatetimeTimezone *pTimezone = datetime_timezone_new ();
    Clock *pClock = clock_new (pTimezone);

    GDateTime *pNow = NULL;

    g_assert_nonnull (pClock);
    pNow = clockGetLocaltime (pClock);
    g_assert_nonnull (pNow);
    g_date_time_unref (pNow);

    g_object_unref (pClock);
    g_object_unref (pTimezone);
}

static void test_clock_timezone_change (void)
{
    DatetimeTimezone *pTimezone = datetime_timezone_new ();
    Clock *pClock = NULL;
    ClockSignal signal = { FALSE, 0 };

    g_object_set (pTimezone, "timezone", "America/New_York", NULL);
    pClock = clock_new (pTimezone);
    g_signal_connect (pClock, "minute-changed", G_CALLBACK (clock_on_minute_changed), &signal);

    clock_assert_timezone (pClock, "America/New_York");

    g_object_set (pTimezone, "timezone", "America/Los_Angeles", NULL);
    g_assert_true (signal.received);
    g_assert_cmpuint (signal.count, ==, 1);
    clock_assert_timezone (pClock, "America/Los_Angeles");

    g_object_unref (pClock);
    g_object_unref (pTimezone);
}

static gboolean clock_signal_received (gpointer pUserData)
{
    return ((ClockSignal *) pUserData)->received;
}

static void test_clock_sleep_event (void)
{
    static const gchar *login1_name = "org.freedesktop.login1";
    static const gchar *login1_path = "/org/freedesktop/login1";
    static const gchar *login1_interface = "org.freedesktop.login1.Manager";
    DatetimeTimezone *pTimezone = datetime_timezone_new ();
    Clock *pClock = NULL;
    GDBusConnection *service_bus = NULL;
    ClockSignal signal = { FALSE, 0 };
    GMainLoop *loop = NULL;
    GVariant *reply = NULL;
    guint owner_id = 0;
    GError *pError = NULL;
    gboolean emitted = FALSE;

    /* Start login1 before constructing the clock. This makes the well-known
     * sender's owner unambiguous when the clock installs its subscription. */
    service_bus = g_dbus_connection_new_for_address_sync (g_test_dbus_get_bus_address (g_clock_test_bus.test_bus),
                                                           G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                           G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                                           NULL,
                                                           NULL,
                                                           &pError);
    g_assert_no_error (pError);
    g_assert_nonnull (service_bus);
    g_dbus_connection_set_exit_on_close (service_bus, FALSE);

    owner_id = g_bus_own_name_on_connection (service_bus,
                                              login1_name,
                                              G_BUS_NAME_OWNER_FLAGS_NONE,
                                              NULL,
                                              NULL,
                                              NULL,
                                              NULL);
    g_assert_cmpuint (owner_id, !=, 0);
    g_assert_true (test_wait_for_name (g_clock_test_bus.system_bus, login1_name, 2000));

    g_object_set (pTimezone, "timezone", "America/New_York", NULL);
    pClock = clock_new (pTimezone);
    g_signal_connect (pClock, "minute-changed", G_CALLBACK (clock_on_minute_changed), &signal);

    /* Let the asynchronous system-bus setup install its signal match. Then
     * place a synchronous bus call behind that AddMatch request. Its reply
     * proves the bus has processed the subscription before we emit the event. */
    test_wait_msec (250);
    reply = g_dbus_connection_call_sync (g_clock_test_bus.system_bus,
                                         "org.freedesktop.DBus",
                                         "/org/freedesktop/DBus",
                                         "org.freedesktop.DBus",
                                         "ListNames",
                                         NULL,
                                         G_VARIANT_TYPE ("(as)"),
                                         G_DBUS_CALL_FLAGS_NONE,
                                         2000,
                                         NULL,
                                         &pError);
    g_assert_no_error (pError);
    g_assert_nonnull (reply);
    g_variant_unref (reply);

    emitted = g_dbus_connection_emit_signal (service_bus,
                                              NULL,
                                              login1_path,
                                              login1_interface,
                                              "PrepareForSleep",
                                              g_variant_new ("(b)", FALSE),
                                              &pError);
    g_assert_no_error (pError);
    g_assert_true (emitted);
    g_assert_true (g_dbus_connection_flush_sync (service_bus, NULL, &pError));
    g_assert_no_error (pError);

    loop = g_main_loop_new (NULL, FALSE);
    g_assert_true (test_wait_until (loop, clock_signal_received, &signal, 2000));
    g_assert_cmpuint (signal.count, ==, 1);

    g_main_loop_unref (loop);
    g_bus_unown_name (owner_id);
    g_dbus_connection_close_sync (service_bus, NULL, NULL);
    g_object_unref (service_bus);
    g_object_unref (pClock);
    g_object_unref (pTimezone);
}

static void test_clock_minute_boundary (void)
{
    DatetimeTimezone *pTimezone = datetime_timezone_new ();
    Clock *pClock = NULL;
    ClockSignal signal = { FALSE, 0 };
    GDateTime *pNow = NULL;
    GDateTime *next_minute = NULL;
    GDateTime *next_boundary = NULL;
    gint64 wait_usec = 0;
    GMainLoop *loop = NULL;

    g_object_set (pTimezone, "timezone", "America/New_York", NULL);
    pClock = clock_new (pTimezone);
    test_wait_msec (250);

    pNow = clockGetLocaltime (pClock);
    next_minute = g_date_time_add_minutes (pNow, 1);
    next_boundary = g_date_time_add_seconds (next_minute, -g_date_time_get_seconds (next_minute));
    wait_usec = g_date_time_difference (next_boundary, pNow);
    g_assert_cmpint (wait_usec, >, 0);

    loop = g_main_loop_new (NULL, FALSE);
    g_signal_connect (pClock, "minute-changed", G_CALLBACK (clock_on_minute_changed), &signal);

    g_assert_true (test_wait_until (loop,
                                   clock_signal_received,
                                   &signal,
                                   (guint) (wait_usec / 1000) + 5000));
    g_assert_cmpuint (signal.count, ==, 1);

    g_main_loop_unref (loop);
    g_date_time_unref (next_boundary);
    g_date_time_unref (next_minute);
    g_date_time_unref (pNow);
    g_object_unref (pClock);
    g_object_unref (pTimezone);
}

int main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    test_environment_init ();
    test_bus_start (&g_clock_test_bus, FALSE);

    g_test_add_func ("/clock/00-create", test_clock_can_be_created);
    g_test_add_func ("/clock/10-timezone-change", test_clock_timezone_change);
    g_test_add_func ("/clock/20-sleep-event", test_clock_sleep_event);
    g_test_add_func ("/clock/99-minute-boundary", test_clock_minute_boundary);

    gint pResult = g_test_run ();
    test_bus_stop (&g_clock_test_bus);

    return pResult;
}
