#include "test-support.h"

#include "engine-eds.h"
#include "planner.h"

#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef EDS_CONFIG_FILE
#pError EDS_CONFIG_FILE must be defined
#endif
#ifndef EDS_ICS_DIR
#pError EDS_ICS_DIR must be defined
#endif

#define EDS_WAIT_MSEC 10000

typedef struct
{
    gchar *home;
    gchar *config_directory;
    gchar *data_directory;
    GTestDBus *bus;
    GDBusConnection *session_bus;
}
EdsFixture;

typedef struct
{
    DatetimeEdsEngine *pEngine;
    DatetimeTimezone *pTimezone;
}
EdsFetchContext;

typedef struct
{
    const gchar *name;
    const gchar *timezone_id;
    gint begin_year;
    gint begin_month;
    gint begin_day;
    gint end_year;
    gint end_month;
    gint end_day;
    gint end_hour;
    gint end_minute;
}
EdsTestCase;

static const EdsTestCase eds_test_cases[] =
{
    { "test-eds-ics-all-day-events", "America/Chicago", 2015, 1, 1, 2015, 6, 30, 23, 59 },
    { "test-eds-ics-repeating-events", "America/Chicago", 2015, 1, 1, 2015, 6, 30, 23, 59 },
    { "test-eds-ics-nonrepeating-events", "America/Chicago", 2015, 1, 1, 2015, 6, 30, 23, 59 },
    { "test-eds-ics-repeating-valarms", "America/Chicago", 2015, 1, 1, 2015, 6, 30, 23, 59 },
    { "test-eds-ics-missing-trigger", "America/Chicago", 2015, 1, 1, 2015, 6, 30, 23, 59 },
    { "test-eds-ics-tzids", "Europe/Berlin", 2015, 7, 1, 2015, 7, 31, 23, 59 },
    { "test-eds-ics-tzids-2", "America/Los_Angeles", 2006, 1, 1, 2015, 12, 31, 23, 59 },
    { "test-eds-ics-tzids-utc", "America/Recife", 2016, 1, 1, 2017, 1, 1, 0, 0 },
    { "test-eds-ics-non-attending-alarms", "America/Recife", 2016, 1, 1, 2016, 6, 30, 23, 59 },
    { "test-eds-ics-repeating-events-with-individual-change", "America/Recife", 2016, 1, 1, 2016, 12, 31, 23, 59 }
};

static const EdsTestCase* eds_find_test_case (const gchar *name)
{
    for (guint index = 0; index < G_N_ELEMENTS (eds_test_cases); index++)
    {
        if (g_strcmp0 (eds_test_cases[index].name, name) == 0)
            return &eds_test_cases[index];
    }

    return NULL;
}

static void eds_remove_directory (const gchar *path)
{
    GDir *directory = g_dir_open (path, 0, NULL);

    if (directory != NULL)
    {
        const gchar *name = NULL;

        while ((name = g_dir_read_name (directory)) != NULL)
        {
            gchar *child = g_build_filename (path, name, NULL);

            if (g_file_test (child, G_FILE_TEST_IS_SYMLINK) ||
                !g_file_test (child, G_FILE_TEST_IS_DIR))
                g_unlink (child);

            else
                eds_remove_directory (child);

            g_free (child);
        }

        g_dir_close (directory);
    }

    g_rmdir (path);
}

static void eds_copy_file (const gchar *source_path, const gchar *destination_path)
{
    GFile *pSource = g_file_new_for_path (source_path);
    GFile *destination = g_file_new_for_path (destination_path);
    GError *pError = NULL;
    gboolean copied = g_file_copy (pSource,
                                   destination,
                                   G_FILE_COPY_OVERWRITE,
                                   NULL,
                                   NULL,
                                   NULL,
                                   &pError);

    g_object_unref (pSource);
    g_object_unref (destination);

    g_assert_no_error (pError);
    g_assert_true (copied);
}

static void eds_set_directory_environment (EdsFixture *fixture, const gchar *name, const gchar *relative_path)
{
    gchar *path = relative_path != NULL
        ? g_build_filename (fixture->home, relative_path, NULL)
        : g_strdup (fixture->home);

    g_setenv (name, path, TRUE);
    g_free (path);
}

static void eds_fixture_start (EdsFixture *fixture, const gchar *test_name)
{
    GError *pError = NULL;
    const gchar * const *system_data_dirs = NULL;

    memset (fixture, 0, sizeof (*fixture));
    test_environment_init ();

    fixture->home = g_dir_make_tmp ("ayatana-indicator-datetime-eds-XXXXXX", &pError);
    g_assert_no_error (pError);
    g_assert_nonnull (fixture->home);

    g_setenv ("HOME", fixture->home, TRUE);
    g_setenv ("TEST_TMP_DIR", fixture->home, TRUE);
    eds_set_directory_environment (fixture, "XDG_RUNTIME_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_CACHE_HOME", ".cache");
    eds_set_directory_environment (fixture, "XDG_CONFIG_HOME", ".config");
    eds_set_directory_environment (fixture, "XDG_DATA_HOME", ".local/share");
    eds_set_directory_environment (fixture, "XDG_DESKTOP_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_DOCUMENTS_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_DOWNLOAD_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_MUSIC_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_PICTURES_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_PUBLICSHARE_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_TEMPLATES_DIR", NULL);
    eds_set_directory_environment (fixture, "XDG_VIDEOS_DIR", NULL);
    g_setenv ("QT_QPA_PLATFORM", "minimal", TRUE);
    g_setenv ("QORGANIZER_EDS_DEBUG", "On", TRUE);
    g_setenv ("GIO_USE_VFS", "local", TRUE);
    g_setenv ("G_MESSAGES_DEBUG", "all", TRUE);
    g_setenv ("G_DBUS_DEBUG", "messages", TRUE);

    fixture->config_directory = g_build_filename (fixture->home,
                                                   ".config", "evolution", "sources", NULL);
    fixture->data_directory = g_build_filename (fixture->home,
                                                 ".local", "share", "evolution", "tasks", "system", NULL);
    g_assert_cmpint (g_mkdir_with_parents (fixture->config_directory, 0700), ==, 0);
    g_assert_cmpint (g_mkdir_with_parents (fixture->data_directory, 0700), ==, 0);

    gchar *config_path = g_build_filename (fixture->config_directory, "system-proxy.source", NULL);
    gchar *ics_filename = g_strdup_printf ("%s.ics", test_name);
    gchar *ics_path = g_build_filename (EDS_ICS_DIR, ics_filename, NULL);
    gchar *destination_ics_path = g_build_filename (fixture->data_directory, "tasks.ics", NULL);
    eds_copy_file (EDS_CONFIG_FILE, config_path);
    eds_copy_file (ics_path, destination_ics_path);
    g_free (destination_ics_path);
    g_free (ics_path);
    g_free (ics_filename);
    g_free (config_path);

    system_data_dirs = g_get_system_data_dirs ();
    fixture->bus = g_test_dbus_new (G_TEST_DBUS_NONE);

    guint service_directory_count = 0;

    for (guint index = 0; system_data_dirs[index] != NULL; index++)
    {
        gchar *service_directory = g_build_filename (system_data_dirs[index], "dbus-1", "services", NULL);

        if (g_file_test (service_directory, G_FILE_TEST_IS_DIR))
        {
            g_test_dbus_add_service_dir (fixture->bus, service_directory);
            service_directory_count++;
        }

        g_free (service_directory);
    }

    g_assert_cmpuint (service_directory_count, >, 0);
    g_test_dbus_up (fixture->bus);
    fixture->session_bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, &pError);
    g_assert_no_error (pError);
    g_assert_nonnull (fixture->session_bus);
    g_dbus_connection_set_exit_on_close (fixture->session_bus, FALSE);

    /* EDS services may also use the system bus. Keep those calls on the same
     * private bus as the session-bus services used by this test. */
    const gchar *address = g_test_dbus_get_bus_address (fixture->bus);
    g_setenv ("DBUS_SYSTEM_BUS_ADDRESS", address, TRUE);

    /* The bus daemon started before DBUS_SYSTEM_BUS_ADDRESS was known, so
     * explicitly pass the address to services it activates. */
    GVariantBuilder activation_environment;
    g_variant_builder_init (&activation_environment, G_VARIANT_TYPE ("a{ss}"));
    g_variant_builder_add (&activation_environment, "{ss}", "DBUS_SYSTEM_BUS_ADDRESS", address);

    GVariant *reply = g_dbus_connection_call_sync (fixture->session_bus,
                                                    "org.freedesktop.DBus",
                                                    "/org/freedesktop/DBus",
                                                    "org.freedesktop.DBus",
                                                    "UpdateActivationEnvironment",
                                                    g_variant_new ("(@a{ss})",
                                                                   g_variant_builder_end (&activation_environment)),
                                                    G_VARIANT_TYPE_UNIT,
                                                    G_DBUS_CALL_FLAGS_NONE,
                                                    -1,
                                                    NULL,
                                                    &pError);
    g_assert_no_error (pError);
    g_assert_nonnull (reply);
    g_variant_unref (reply);
}

static void eds_fixture_stop (EdsFixture *fixture)
{
    if (fixture->session_bus != NULL)
    {
        if (!g_dbus_connection_is_closed (fixture->session_bus))
            g_dbus_connection_close_sync (fixture->session_bus, NULL, NULL);
        g_clear_object (&fixture->session_bus);
    }

    if (fixture->bus != NULL)
    {
        g_test_dbus_down (fixture->bus);
        g_clear_object (&fixture->bus);
    }

    g_unsetenv ("DBUS_SYSTEM_BUS_ADDRESS");

    if (fixture->home != NULL)
    {
        if (g_test_failed ())
            g_message ("EDS test sandbox retained at %s", fixture->home);

        else
        {
            g_usleep (5 * G_USEC_PER_SEC);
            eds_remove_directory (fixture->home);
        }
    }

    g_clear_pointer (&fixture->config_directory, g_free);
    g_clear_pointer (&fixture->data_directory, g_free);
    g_clear_pointer (&fixture->home, g_free);
}

static void eds_fetch_appointments (gpointer pUserData, GDateTime *pBegin, GDateTime *pEnd, DatetimePlannerAppointmentsReadyFunc pCallback, gpointer pCallbackData)
{
    EdsFetchContext *context = pUserData;

    datetime_eds_engine_get_appointments (context->pEngine,
                                          pBegin,
                                          pEnd,
                                          context->pTimezone,
                                          pCallback,
                                          pCallbackData);
}

static void eds_fetch_context_free (EdsFetchContext *context)
{
    if (context == NULL)
        return;

    datetime_eds_engine_shutdown (context->pEngine);
    g_clear_object (&context->pEngine);
    g_clear_object (&context->pTimezone);
    g_free (context);
}

static gboolean eds_has_appointments (gpointer pUserData)
{
    DatetimeRangePlanner *pPlanner = pUserData;
    const GPtrArray *lAppointments = datetime_range_planner_get_appointments (pPlanner);

    return lAppointments != NULL && lAppointments->len > 0;
}

static GDateTime* eds_datetime (GTimeZone *pTimezone, gint nYear, gint nMonth, gint nDay, gint nHour, gint nMinute, gdouble fSeconds)
{
    return g_date_time_new (pTimezone, nYear, nMonth, nDay, nHour, nMinute, fSeconds);
}

static gboolean eds_color_is_known (const gchar *sColor)
{
    return g_strcmp0 (sColor, "#becedd") == 0 || g_strcmp0 (sColor, "#62a0ea") == 0;
}

static void eds_assert_appointment (const Appointment *pAppointment, GTimeZone *pTimezone, const gchar *sUid, const gchar *sSummary, gint begin_year, gint begin_month, gint begin_day, gint begin_hour, gint begin_minute, gint end_year, gint end_month, gint end_day, gint end_hour, gint end_minute)
{
    GDateTime *expected_begin = eds_datetime (pTimezone, begin_year, begin_month, begin_day,
                                               begin_hour, begin_minute, 0);
    GDateTime *expected_end = eds_datetime (pTimezone, end_year, end_month, end_day,
                                             end_hour, end_minute, 0);

    g_assert_cmpstr (pAppointment->sUid, ==, sUid);
    g_assert_cmpstr (pAppointment->sSummary, ==, sSummary);
    g_assert_cmpint (g_date_time_compare (pAppointment->pBegin, expected_begin), ==, 0);
    g_assert_cmpint (g_date_time_compare (pAppointment->pEnd, expected_end), ==, 0);

    g_date_time_unref (expected_end);
    g_date_time_unref (expected_begin);
}

static void eds_test_run (const gchar *test_name, const gchar *timezone_id, gint begin_year, gint begin_month, gint begin_day, gint end_year, gint end_month, gint end_day, gint end_hour, gint end_minute)
{
    EdsFixture fixture;
    EdsFetchContext *context = NULL;
    DatetimeRangePlanner *pPlanner = NULL;
    GTimeZone *pTimezone = NULL;
    GDateTime *range_begin = NULL;
    GDateTime *range_end = NULL;
    GMainLoop *loop = NULL;

    eds_fixture_start (&fixture, test_name);

    pTimezone = g_time_zone_new_identifier (timezone_id);

    if (pTimezone == NULL)
        pTimezone = g_time_zone_new_utc ();

    context = g_new0 (EdsFetchContext, 1);
    context->pEngine = datetime_eds_engine_new ();
    context->pTimezone = datetime_timezone_new ();
    g_object_set (context->pTimezone, "timezone", timezone_id, NULL);
    pPlanner = datetime_range_planner_new (context->pTimezone,
                                           eds_fetch_appointments,
                                           context,
                                           (GDestroyNotify) eds_fetch_context_free);

    range_begin = eds_datetime (pTimezone, begin_year, begin_month, begin_day, 0, 0, 0);
    range_end = eds_datetime (pTimezone, end_year, end_month, end_day, end_hour, end_minute, 59.5);
    loop = g_main_loop_new (NULL, FALSE);

    datetime_range_planner_set_range (pPlanner, range_begin, range_end);
    g_assert_true (test_wait_until (loop, eds_has_appointments, pPlanner, EDS_WAIT_MSEC));

    const GPtrArray *lAppointments = datetime_range_planner_get_appointments (pPlanner);
    g_assert_nonnull (lAppointments);

    if (g_str_equal (test_name, "test-eds-ics-all-day-events"))
    {
        g_assert_cmpuint (lAppointments->len, ==, 1);
        eds_assert_appointment (g_ptr_array_index ((GPtrArray *) lAppointments, 0), pTimezone,
                                "20150521T111538Z-7449-1000-3572-0", "Memorial Day",
                                2015, 5, 25, 0, 0, 2015, 5, 26, 0, 0);
        g_assert_true (eds_color_is_known (((Appointment *) g_ptr_array_index ((GPtrArray *) lAppointments, 0))->sColor));
    }
    else if (g_str_equal (test_name, "test-eds-ics-repeating-events"))
    {
        static const gint expected_days[] = { 8, 15, 22, 29, 5, 12, 19, 26 };
        g_assert_cmpuint (lAppointments->len, ==, G_N_ELEMENTS (expected_days));

        for (guint index = 0; index < G_N_ELEMENTS (expected_days); index++)
        {
            gint nMonth = index < 4 ? 5 : 6;
            Appointment *pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, index);
            GDateTime *expected = eds_datetime (pTimezone, 2015, nMonth, expected_days[index], 16, 40, 0);
            g_assert_cmpstr (pAppointment->sUid, ==, "20150507T211449Z-4262-32011-1418-1");
            g_assert_cmpstr (pAppointment->sSummary, ==, "Alarm");
            g_assert_cmpint (g_date_time_compare (pAppointment->pBegin, expected), ==, 0);
            g_assert_true (eds_color_is_known (pAppointment->sColor));
            g_date_time_unref (expected);
        }
    }
    else if (g_str_equal (test_name, "test-eds-ics-nonrepeating-events"))
    {
        g_assert_cmpuint (lAppointments->len, ==, 1);
        eds_assert_appointment (g_ptr_array_index ((GPtrArray *) lAppointments, 0), pTimezone,
                                "20150520T000726Z-3878-32011-1770-81", "Alarm",
                                2015, 5, 20, 20, 0, 2015, 5, 20, 20, 0);
        g_assert_true (eds_color_is_known (((Appointment *) g_ptr_array_index ((GPtrArray *) lAppointments, 0))->sColor));
    }
    else if (g_str_equal (test_name, "test-eds-ics-repeating-valarms"))
    {
        Appointment *pAppointment = NULL;
        GDateTime *expected_begin = eds_datetime (pTimezone, 2015, 4, 24, 13, 35, 0);
        GDateTime *expected_end = eds_datetime (pTimezone, 2015, 4, 24, 14, 35, 54);

        g_assert_cmpuint (lAppointments->len, ==, 1);
        pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, 0);
        g_assert_cmpstr (pAppointment->sUid, ==, "20150405T213247Z-4371-32011-1698-1");
        g_assert_cmpstr (pAppointment->sSummary, ==, "London Sprint Flight");
        g_assert_cmpint (g_date_time_compare (pAppointment->pBegin, expected_begin), ==, 0);
        g_assert_cmpint (g_date_time_compare (pAppointment->pEnd, expected_end), ==, 0);

        g_date_time_unref (expected_end);
        g_date_time_unref (expected_begin);
    }
    else if (g_str_equal (test_name, "test-eds-ics-missing-trigger"))
    {
        Appointment *pAppointment = NULL;
        g_assert_cmpuint (lAppointments->len, ==, 14);

        for (guint index = 0; index < lAppointments->len; index++)
        {
            gint nDay = index == 0 ? 18 : 18 + (gint) index - 1;
            gint nHour = 10;
            gint nMinute = index == 0 ? 0 : 1;
            GDateTime *expected = eds_datetime (pTimezone, 2015, 6, nDay, nHour, nMinute, 0);
            pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, index);
            g_assert_cmpstr (pAppointment->sUid, ==,
                             index == 0 ? "20150617T211838Z-6217-32011-2036-1" :
                                          "20150617T211913Z-6217-32011-2036-5");
            g_assert_cmpstr (pAppointment->sSummary, ==, index == 0 ? "One Time Alarm" : "Recurring Alarm");
            g_assert_cmpint (g_date_time_compare (pAppointment->pBegin, expected), ==, 0);
            g_assert_true (eds_color_is_known (pAppointment->sColor));
            g_date_time_unref (expected);
        }
    }
    else if (g_str_equal (test_name, "test-eds-ics-tzids"))
    {
        g_assert_cmpuint (lAppointments->len, ==, 1);
        eds_assert_appointment (g_ptr_array_index ((GPtrArray *) lAppointments, 0), pTimezone,
                                "8ggc30kh89qql8vjumgtug7l14", "Hello",
                                2015, 7, 1, 20, 0, 2015, 7, 1, 22, 0);
    }
    else if (g_str_equal (test_name, "test-eds-ics-tzids-2"))
    {
        g_assert_cmpuint (lAppointments->len, ==, 1);
        eds_assert_appointment (g_ptr_array_index ((GPtrArray *) lAppointments, 0), pTimezone,
                                "109264742", "National Incubator Initiative for Clean Energy (NIICE) FOA: Pre-Concept Paper Informational Webinar",
                                2014, 1, 21, 11, 0, 2014, 1, 21, 13, 0);
    }
    else if (g_str_equal (test_name, "test-eds-ics-tzids-utc"))
    {
        g_assert_cmpuint (lAppointments->len, ==, 1);
        eds_assert_appointment (g_ptr_array_index ((GPtrArray *) lAppointments, 0), pTimezone,
                                "20160322T132738Z", "UTC event",
                                2016, 3, 22, 15, 0, 2016, 3, 22, 16, 0);
    }
    else if (g_str_equal (test_name, "test-eds-ics-non-attending-alarms"))
    {
        static const gint expected_days[] = { 4, 5, 6 };
        g_assert_cmpuint (lAppointments->len, ==, G_N_ELEMENTS (expected_days));

        for (guint index = 0; index < G_N_ELEMENTS (expected_days); index++)
        {
            Appointment *pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, index);
            GDateTime *expected = eds_datetime (pTimezone, 2016, 4, expected_days[index], 16, 0, 0);
            g_assert_cmpint (g_date_time_compare (pAppointment->pBegin, expected), ==, 0);
            g_date_time_unref (expected);
        }
    }
    else if (g_str_equal (test_name, "test-eds-ics-repeating-events-with-individual-change"))
    {
        static const gint expected_days[] = { 20, 21, 22, 23, 24, 25, 26, 27, 28, 29 };
        g_assert_cmpuint (lAppointments->len, ==, G_N_ELEMENTS (expected_days));

        for (guint index = 0; index < G_N_ELEMENTS (expected_days); index++)
        {
            Appointment *pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, index);
            GDateTime *expected = eds_datetime (pTimezone,
                                                2016, 6, expected_days[index],
                                                index == 4 ? 20 : 10, 0, 0);
            g_assert_cmpstr (pAppointment->sSummary, ==,
                             index == 4 ? "At night" : "Every day and every night");
            g_assert_cmpint (g_date_time_compare (pAppointment->pBegin, expected), ==, 0);
            g_date_time_unref (expected);
        }
    }
    else
        g_assert_not_reached ();

    g_main_loop_unref (loop);
    g_date_time_unref (range_end);
    g_date_time_unref (range_begin);
    g_object_unref (pPlanner);
    g_time_zone_unref (pTimezone);
    eds_fixture_stop (&fixture);
}

static gboolean test_eds_fatal_log_handler (const gchar *log_domain, GLogLevelFlags log_level, const gchar *message, gpointer pUserData G_GNUC_UNUSED)
{
    if (g_strcmp0 (log_domain, "libecal") == 0 &&
        (log_level & G_LOG_LEVEL_MASK) == G_LOG_LEVEL_WARNING &&
        g_strstr_len (message, -1, "e_cal_component_set_dtend: runtime check failed:") != NULL)

        return FALSE;

    return TRUE;
}

static void test_eds_case (gconstpointer pUserData)
{
    const EdsTestCase *test_case = pUserData;

    /* libecal's recurrence expansion currently attempts to set DTEND on
     * VTODO components. That setter is only valid for VEVENT/FREEBUSY. Keep
     * this one upstream warning non-fatal without relaxing other test logs. */
    g_test_log_set_fatal_handler (test_eds_fatal_log_handler, NULL);

    eds_test_run (test_case->name,
                  test_case->timezone_id,
                  test_case->begin_year,
                  test_case->begin_month,
                  test_case->begin_day,
                  test_case->end_year,
                  test_case->end_month,
                  test_case->end_day,
                  test_case->end_hour,
                  test_case->end_minute);
}

int main (int argc, char **argv)
{
    if (argc < 2 || argv[1][0] == '-')
    {
        g_printerr ("Usage: %s TEST_NAME [GLib test options]\n", argv[0]);
        g_printerr ("Available tests:\n");

        for (guint index = 0; index < G_N_ELEMENTS (eds_test_cases); index++)
            g_printerr ("  %s\n", eds_test_cases[index].name);

        return EXIT_FAILURE;
    }

    const EdsTestCase *test_case = eds_find_test_case (argv[1]);

    if (test_case == NULL)
    {
        g_printerr ("Unknown EDS test: %s\n", argv[1]);

        return EXIT_FAILURE;
    }

    /* Remove the scenario name before g_test_init() parses its own options. */
    for (gint index = 1; index < argc; index++)
        argv[index] = argv[index + 1];
    argc--;

    g_test_init (&argc, &argv, NULL);

    gchar *test_path = g_strdup_printf ("/eds/%s", test_case->name);
    g_test_add_data_func (test_path, test_case, test_eds_case);
    g_free (test_path);

    return g_test_run ();
}
