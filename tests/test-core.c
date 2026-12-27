#include "test-support.h"

#include "actions.h"
#include "appointment.h"
#include "date-time.h"
#include "dbus-shared.h"
#include "formatter.h"
#include "locations.h"
#include "menu.h"
#include "planner.h"
#include "settings.h"
#include "timezone.h"

#include <locale.h>
#include <stdlib.h>
#include <string.h>

#ifndef SCHEMA_DIR
#pError SCHEMA_DIR must be defined
#endif

typedef enum
{
    TEST_ACTION_NONE,
    TEST_ACTION_OPEN_APPOINTMENT,
    TEST_ACTION_OPEN_CALENDAR,
    TEST_ACTION_OPEN_SETTINGS,
    TEST_ACTION_SET_LOCATION
}
TestAction;

static TestBus g_test_bus;

typedef struct
{
    Settings *pSettings;
    GDateTime *pNow;
    GDateTime *calendar_month;
    GPtrArray *calendar_appointments;
    GPtrArray *upcoming_appointments;
    GPtrArray *pLocations;
    GArray *history;
    Appointment *last_appointment;
    GDateTime *last_date;
    gchar *last_timezone;
    gboolean has_calendar_app;
    gboolean calendar_date_updated;
}
TestModel;

static GPtrArray* test_appointment_array_new (void)
{
    return g_ptr_array_new_with_free_func ((GDestroyNotify) appointmentFree);
}

static GPtrArray* test_location_array_new (void)
{
    return g_ptr_array_new_with_free_func ((GDestroyNotify) datetime_location_free);
}

static GPtrArray* test_appointment_array_copy (const GPtrArray *pSource)
{
    GPtrArray *copy = test_appointment_array_new ();

    for (guint index = 0; pSource != NULL && index < pSource->len; index++)
        g_ptr_array_add (copy, appointmentCopy (g_ptr_array_index ((GPtrArray *) pSource, index)));

    return copy;
}

static GPtrArray* test_location_array_copy (const GPtrArray *pSource)
{
    GPtrArray *copy = test_location_array_new ();

    for (guint index = 0; pSource != NULL && index < pSource->len; index++)
        g_ptr_array_add (copy, datetime_location_copy (g_ptr_array_index ((GPtrArray *) pSource, index)));

    return copy;
}

static TestModel* test_model_new (void)
{
    TestModel *model = g_new0 (TestModel, 1);

    model->pSettings = settings_new ();
    model->pNow = g_date_time_new_now_local ();
    model->calendar_month = g_date_time_ref (model->pNow);
    model->calendar_appointments = test_appointment_array_new ();
    model->upcoming_appointments = test_appointment_array_new ();
    model->pLocations = test_location_array_new ();
    model->history = g_array_new (FALSE, FALSE, sizeof (TestAction));
    model->has_calendar_app = TRUE;

    return model;
}

static void test_model_free (TestModel *model)
{
    if (model == NULL)
        return;

    g_clear_object (&model->pSettings);
    g_clear_pointer (&model->pNow, g_date_time_unref);
    g_clear_pointer (&model->calendar_month, g_date_time_unref);
    g_clear_pointer (&model->calendar_appointments, g_ptr_array_unref);
    g_clear_pointer (&model->upcoming_appointments, g_ptr_array_unref);
    g_clear_pointer (&model->pLocations, g_ptr_array_unref);
    g_clear_pointer (&model->history, g_array_unref);
    g_clear_pointer (&model->last_appointment, appointmentFree);
    g_clear_pointer (&model->last_date, g_date_time_unref);
    g_clear_pointer (&model->last_timezone, g_free);
    g_free (model);
}

static void test_model_record (TestModel *model, TestAction action)
{
    g_array_append_val (model->history, action);
}

static GDateTime* test_model_get_now (gpointer pUserData)
{
    TestModel *model = pUserData;

    return model->pNow != NULL ? g_date_time_ref (model->pNow) : NULL;
}

static GDateTime* test_model_get_month (gpointer pUserData)
{
    TestModel *model = pUserData;

    return model->calendar_month != NULL ? g_date_time_ref (model->calendar_month) : NULL;
}

static GPtrArray* test_model_get_calendar_appointments (gpointer pUserData)
{
    return test_appointment_array_copy (((TestModel *) pUserData)->calendar_appointments);
}

static GPtrArray* test_model_get_upcoming_appointments (gpointer pUserData)
{
    return test_appointment_array_copy (((TestModel *) pUserData)->upcoming_appointments);
}

static GPtrArray* test_model_get_locations (gpointer pUserData)
{
    return test_location_array_copy (((TestModel *) pUserData)->pLocations);
}

static void test_model_set_calendar_date (gpointer pUserData, GDateTime *pDate, gboolean update_calendar)
{
    TestModel *model = pUserData;

    g_clear_pointer (&model->calendar_month, g_date_time_unref);
    model->calendar_month = g_date_time_ref (pDate);
    model->calendar_date_updated = update_calendar;
}

static void test_model_open_appointment (gpointer pUserData, const Appointment *pAppointment, GDateTime *pDate)
{
    TestModel *model = pUserData;

    test_model_record (model, TEST_ACTION_OPEN_APPOINTMENT);
    g_clear_pointer (&model->last_appointment, appointmentFree);
    model->last_appointment = appointmentCopy (pAppointment);
    g_clear_pointer (&model->last_date, g_date_time_unref);
    model->last_date = pDate != NULL ? g_date_time_ref (pDate) : NULL;
}

static void test_model_open_calendar (gpointer pUserData, GDateTime *pDate)
{
    TestModel *model = pUserData;

    test_model_record (model, TEST_ACTION_OPEN_CALENDAR);
    g_clear_pointer (&model->last_date, g_date_time_unref);
    model->last_date = pDate != NULL ? g_date_time_ref (pDate) : NULL;
}

static void test_model_open_settings (gpointer pUserData)
{
    test_model_record (pUserData, TEST_ACTION_OPEN_SETTINGS);
}

static void test_model_set_location (gpointer pUserData, const gchar *pTimezone)
{
    TestModel *model = pUserData;

    test_model_record (model, TEST_ACTION_SET_LOCATION);
    g_free (model->last_timezone);
    model->last_timezone = g_strdup (pTimezone);
}

static gboolean test_model_has_calendar_app (gpointer pUserData)
{
    return ((TestModel *) pUserData)->has_calendar_app;
}

static GDateTime* test_formatter_get_now (gpointer pUserData)
{
    return test_model_get_now (pUserData);
}

static Actions* test_actions_new (TestModel *model)
{
    ActionsCallbacks pCallbacks = { 0 };

    pCallbacks.getLocalTime = test_model_get_now;
    pCallbacks.getCalendarMonth = test_model_get_month;
    pCallbacks.getCalendarAppointments = test_model_get_calendar_appointments;
    pCallbacks.getUpcomingAppointments = test_model_get_upcoming_appointments;
    pCallbacks.setCalendarDate = test_model_set_calendar_date;
    pCallbacks.openAppointment = test_model_open_appointment;
    pCallbacks.openCalendarApp = test_model_open_calendar;
    pCallbacks.openSettingsApp = test_model_open_settings;
    pCallbacks.setLocation = test_model_set_location;

    return actions_new (model->pSettings, &pCallbacks, model, NULL);
}

static DatetimeFormatter* test_formatter_new (TestModel *model)
{
    return datetime_formatter_new_with_callback (model->pSettings, test_formatter_get_now, model);
}

static DatetimeMenu* test_menu_new (TestModel *model, DatetimeFormatter *pFormatter, gboolean bGreeter)
{
    DatetimeMenuCallbacks cCallbacks = { 0 };

    cCallbacks.get_now = test_model_get_now;
    cCallbacks.getCalendarMonth = test_model_get_month;
    cCallbacks.getUpcomingAppointments = test_model_get_upcoming_appointments;
    cCallbacks.get_locations = test_model_get_locations;
    cCallbacks.has_calendar_app = test_model_has_calendar_app;

    return datetime_menu_new (bGreeter,
                              pFormatter,
                              &cCallbacks,
                              model,
                              NULL);
}

static Appointment* test_appointment_new (const gchar *sUid, const gchar *sColor, const gchar *sSummary, GDateTime *pBegin, GDateTime *pEnd)
{
    return appointmentNew (sUid, sColor, sSummary, pBegin, pEnd);
}

static void test_datetime_boundaries (void)
{
    GRand *random = g_rand_new_with_seed (0xD47E);
    GTimeZone *pTimezone = g_time_zone_new_utc ();

    for (guint index = 0; index < 10000; index++)
    {
        GDateTime *point = datetime_new (pTimezone,
                                        g_rand_int_range (random, 1970, 3000),
                                        g_rand_int_range (random, 1, 13),
                                        g_rand_int_range (random, 1, 29),
                                        g_rand_int_range (random, 0, 24),
                                        g_rand_int_range (random, 0, 60),
                                        g_rand_double_range (random, 0.0, 60.0));
        gint nYear = 0;
        gint nMonth = 0;
        gint nDay = 0;
        datetime_get_ymd (point, &nYear, &nMonth, &nDay);

        GDateTime *start_month = datetime_start_of_month (point, pTimezone);
        GDateTime *start_day = datetime_start_of_day (point, pTimezone);
        GDateTime *start_minute = datetime_start_of_minute (point, pTimezone);
        GDateTime *end_day = datetime_end_of_day (point, pTimezone);
        GDateTime *end_month = datetime_end_of_month (point, pTimezone);
        gint check_year = 0;
        gint check_month = 0;
        gint check_day = 0;

        datetime_get_ymd (start_month, &check_year, &check_month, &check_day);
        g_assert_cmpint (check_year, ==, nYear);
        g_assert_cmpint (check_month, ==, nMonth);
        g_assert_cmpint (check_day, ==, 1);
        g_assert_cmpint (datetime_get_hour (start_month), ==, 0);
        g_assert_cmpint (datetime_get_minute (start_month), ==, 0);
        g_assert_cmpfloat (datetime_get_seconds (start_month), ==, 0.0);

        datetime_get_ymd (start_day, &check_year, &check_month, &check_day);
        g_assert_cmpint (check_year, ==, nYear);
        g_assert_cmpint (check_month, ==, nMonth);
        g_assert_cmpint (check_day, ==, nDay);
        g_assert_cmpint (datetime_get_hour (start_day), ==, 0);
        g_assert_cmpint (datetime_get_minute (start_day), ==, 0);
        g_assert_cmpfloat (datetime_get_seconds (start_day), ==, 0.0);

        datetime_get_ymd (start_minute, &check_year, &check_month, &check_day);
        g_assert_cmpint (check_year, ==, nYear);
        g_assert_cmpint (check_month, ==, nMonth);
        g_assert_cmpint (check_day, ==, nDay);
        g_assert_cmpint (datetime_get_hour (start_minute), ==, datetime_get_hour (point));
        g_assert_cmpint (datetime_get_minute (start_minute), ==, datetime_get_minute (point));
        g_assert_cmpfloat (datetime_get_seconds (start_minute), ==, 0.0);

        GDateTime *next_day = g_date_time_add_days (point, 1);
        GDateTime *next_day_start = datetime_start_of_day (next_day, pTimezone);
        GDateTime *end_day_plus_second = datetime_add_full (end_day, 0, 0, 0, 0, 0, 1.0);
        g_assert_cmpint (g_date_time_compare (next_day_start, end_day_plus_second), ==, 0);

        GDateTime *plus_month = g_date_time_add_days (point, 31);
        GDateTime *plus_month_start = datetime_start_of_month (plus_month, pTimezone);
        GDateTime *end_month_plus_second = datetime_add_full (end_month, 0, 0, 0, 0, 0, 1.0);
        g_assert_cmpint (g_date_time_compare (plus_month_start, end_month_plus_second), ==, 0);

        g_date_time_unref (end_month_plus_second);
        g_date_time_unref (plus_month_start);
        g_date_time_unref (plus_month);
        g_date_time_unref (end_day_plus_second);
        g_date_time_unref (next_day_start);
        g_date_time_unref (next_day);
        g_date_time_unref (end_month);
        g_date_time_unref (end_day);
        g_date_time_unref (start_minute);
        g_date_time_unref (start_day);
        g_date_time_unref (start_month);
        g_date_time_unref (point);
    }

    g_time_zone_unref (pTimezone);
    g_rand_free (random);
}

static void test_appointment_ownership (void)
{
    GDateTime *pBegin = g_date_time_new_utc (2026, 12, 22, 10, 30, 0);
    GDateTime *pEnd = g_date_time_new_utc (2026, 12, 22, 11, 30, 0);
    Appointment *pAppointment = test_appointment_new ("uid", "#ffffff", "Meeting", pBegin, pEnd);
    Appointment *copy = appointmentCopy (pAppointment);

    g_assert_nonnull (pAppointment);
    g_assert_nonnull (copy);
    g_assert_true (pAppointment != copy);
    g_assert_true (pAppointment->sUid != copy->sUid);
    g_assert_true (pAppointment->sColor != copy->sColor);
    g_assert_true (pAppointment->sSummary != copy->sSummary);
    g_assert_true (pAppointment->pBegin == copy->pBegin);
    g_assert_true (pAppointment->pEnd == copy->pEnd);
    g_assert_true (appointmentEqual (pAppointment, copy));

    g_free (pAppointment->sUid);
    pAppointment->sUid = g_strdup ("different");
    g_assert_false (appointmentEqual (pAppointment, copy));

    appointmentFree (copy);
    appointmentFree (pAppointment);
    g_date_time_unref (pEnd);
    g_date_time_unref (pBegin);

    Appointment *pFirst = appointmentNew (NULL, NULL, NULL, NULL, NULL);
    Appointment *pSecond = appointmentNew (NULL, NULL, NULL, NULL, NULL);
    g_assert_true (appointmentEqual (pFirst, pSecond));
    g_assert_true (appointmentEqual (NULL, NULL));
    g_assert_false (appointmentEqual (pFirst, NULL));
    appointmentFree (pSecond);
    appointmentFree (pFirst);
}

static void test_settings_properties (void)
{
    static const gchar *boolean_properties[] =
    {
        SETTINGS_SHOW_SECONDS_S,
        SETTINGS_SHOW_DATE_S,
        SETTINGS_SHOW_DAY_S,
        SETTINGS_SHOW_WEEK_NUMBERS_S,
        SETTINGS_SHOW_YEAR_S
    };
    static const gchar *string_properties[] =
    {
        SETTINGS_CUSTOM_TIME_FORMAT_S
    };
    static const TimeFormatMode modes[] =
    {
        TIME_FORMAT_MODE_LOCALE_DEFAULT,
        TIME_FORMAT_MODE_12_HOUR,
        TIME_FORMAT_MODE_24_HOUR
    };

    GSettings *backend = g_settings_new (SETTINGS_INTERFACE);
    Settings *pSettings = settings_new_live ();
    gchar **default_locations = NULL;

    g_settings_reset (backend, SETTINGS_LOCATIONS_S);
    default_locations = g_settings_get_strv (backend, SETTINGS_LOCATIONS_S);
    g_assert_nonnull (default_locations);
    g_assert_null (default_locations[0]);
    g_strfreev (default_locations);

    for (guint index = 0; index < G_N_ELEMENTS (boolean_properties); index++)
    {
        gboolean pValue = FALSE;
        g_object_get (pSettings, boolean_properties[index], &pValue, NULL);
        g_assert_cmpint (pValue, ==, g_settings_get_boolean (backend, boolean_properties[index]));

        g_settings_set_boolean (backend, boolean_properties[index], FALSE);
        g_object_get (pSettings, boolean_properties[index], &pValue, NULL);
        g_assert_false (pValue);
        g_settings_set_boolean (backend, boolean_properties[index], TRUE);
        g_object_get (pSettings, boolean_properties[index], &pValue, NULL);
        g_assert_true (pValue);

        g_object_set (pSettings, boolean_properties[index], FALSE, NULL);
        g_assert_false (g_settings_get_boolean (backend, boolean_properties[index]));
        g_object_set (pSettings, boolean_properties[index], TRUE, NULL);
        g_assert_true (g_settings_get_boolean (backend, boolean_properties[index]));
    }

    for (guint index = 0; index < G_N_ELEMENTS (string_properties); index++)
    {
        gchar *pValue = NULL;
        g_object_set (pSettings, string_properties[index], "alpha", NULL);
        g_object_get (pSettings, string_properties[index], &pValue, NULL);
        g_assert_cmpstr (pValue, ==, "alpha");
        g_free (pValue);
        g_object_set (pSettings, string_properties[index], "beta", NULL);
        gchar *backend_value = g_settings_get_string (backend, string_properties[index]);
        g_assert_cmpstr (backend_value, ==, "beta");
        g_free (backend_value);
    }

    for (guint index = 0; index < G_N_ELEMENTS (modes); index++)
    {
        TimeFormatMode mode = TIME_FORMAT_MODE_LOCALE_DEFAULT;
        g_settings_set_enum (backend, SETTINGS_TIME_FORMAT_S, modes[index]);
        g_object_get (pSettings, SETTINGS_TIME_FORMAT_S, &mode, NULL);
        g_assert_cmpint (mode, ==, modes[index]);
        g_object_set (pSettings, SETTINGS_TIME_FORMAT_S, modes[index], NULL);
        g_assert_cmpint (g_settings_get_enum (backend, SETTINGS_TIME_FORMAT_S), ==, modes[index]);
    }

    const gchar *locations_a[] =
    {
        "America/Los_Angeles",
        "America/Chicago",
        "Europe/London",
        NULL
    };
    const gchar *locations_b[] =
    {
        "America/Denver",
        "Europe/London",
        "Europe/Berlin",
        NULL
    };

    g_settings_set_strv (backend, SETTINGS_LOCATIONS_S, locations_a);
    gchar **pLocations = NULL;
    g_object_get (pSettings, SETTINGS_LOCATIONS_S, &pLocations, NULL);

    for (guint index = 0; locations_a[index] != NULL; index++)
        g_assert_cmpstr (pLocations[index], ==, locations_a[index]);
    g_strfreev (pLocations);

    g_object_set (pSettings, SETTINGS_LOCATIONS_S, (gchar **) locations_b, NULL);
    gchar **backend_locations = g_settings_get_strv (backend, SETTINGS_LOCATIONS_S);

    for (guint index = 0; locations_b[index] != NULL; index++)
        g_assert_cmpstr (backend_locations[index], ==, locations_b[index]);
    g_assert_null (backend_locations[3]);
    g_strfreev (backend_locations);

    g_object_unref (pSettings);
    g_object_unref (backend);
}

typedef struct
{
    const gchar *sUid;
    const gchar *sSummary;
    gint begin_month;
    gint begin_day;
    gint begin_hour;
    gint begin_minute;
    gint end_month;
    gint end_day;
    gint end_hour;
    gint end_minute;
}
TestMenuAppointment;

static Appointment* test_menu_appointment_new (GTimeZone *pTimezone, const TestMenuAppointment *pSource)
{
    gint nEndYear = pSource->end_month < pSource->begin_month ? 2017 : 2016;
    GDateTime *pBegin = g_date_time_new (pTimezone, 2016, pSource->begin_month, pSource->begin_day,
                                        pSource->begin_hour, pSource->begin_minute, 0);
    GDateTime *pEnd = g_date_time_new (pTimezone, nEndYear, pSource->end_month, pSource->end_day,
                                      pSource->end_hour, pSource->end_minute, 0);
    Appointment *pAppointment = appointmentNew (pSource->sUid, NULL, pSource->sSummary, pBegin, pEnd);

    g_date_time_unref (pEnd);
    g_date_time_unref (pBegin);

    return pAppointment;
}

static GPtrArray* test_menu_appointments_from_uids (const GPtrArray *pool, const gchar * const *uids, gboolean reverse)
{
    GPtrArray *lAppointments = test_appointment_array_new ();
    guint nCount = 0;

    while (uids[nCount] != NULL)
        nCount++;

    for (guint nOffset = 0; nOffset < nCount; nOffset++)
    {
        guint nIndex = reverse ? nCount - nOffset - 1 : nOffset;
        gboolean bFound = FALSE;

        for (guint nCandidate = 0; nCandidate < pool->len; nCandidate++)
        {
            Appointment *pCandidate = g_ptr_array_index ((GPtrArray *) pool, nCandidate);

            if (g_strcmp0 (pCandidate->sUid, uids[nIndex]) == 0)
            {
                g_ptr_array_add (lAppointments, appointmentCopy (pCandidate));
                bFound = TRUE;

                break;
            }
        }

        g_assert_true (bFound);
    }

    return lAppointments;
}

static void test_menu_appointments_assert_uids (const GPtrArray *lAppointments, const gchar * const *expected_uids)
{
    guint nExpected = 0;

    while (expected_uids[nExpected] != NULL)
        nExpected++;

    g_assert_cmpuint (lAppointments->len, ==, nExpected);

    for (guint nIndex = 0; nIndex < nExpected; nIndex++)
    {
        Appointment *pAppointment = g_ptr_array_index ((GPtrArray *) lAppointments, nIndex);
        g_assert_cmpstr (pAppointment->sUid, ==, expected_uids[nIndex]);
    }
}

static void test_menu_appointment_display (void)
{
    static const TestMenuAppointment lDefinitions[] =
    {
        { "airport", "Pick Aunt Mabel up at the airport", 12, 24, 10, 0, 12, 24, 10, 0 },
        { "candle", "Christmas Eve Candle Service", 12, 24, 22, 0, 12, 24, 23, 0 },
        { "christmas", "Christmas", 12, 25, 0, 0, 12, 26, 0, 0 },
        { "santa", "Time to set out cookies and milk for Santa", 12, 25, 1, 0, 12, 25, 1, 0 },
        { "bike", "Remember to put out the bike, it's in the garage", 12, 25, 1, 0, 12, 25, 1, 0 },
        { "lunch", "Christmas Lunch at Grandma's", 12, 25, 12, 0, 12, 25, 14, 0 },
        { "boxing", "Boxing Day", 12, 26, 0, 0, 12, 27, 0, 0 },
        { "new-years-eve", "New Years' Eve", 12, 31, 0, 0, 1, 1, 0, 0 },
        { "expired", "An event that has already ended", 12, 25, 0, 30, 12, 25, 1, 0 },
        { "ongoing", "An event that is still ongoing", 12, 25, 0, 45, 12, 25, 1, 1 }
    };
    typedef struct
    {
        const gchar *description;
        gint nDay;
        gint nHour;
        gint nMinute;
        gint pSecond;
        const gchar * const *input_uids;
        const gchar * const *expected_uids;
        guint nMaxItems;
    }
    TestMenuAppointmentCase;

    static const gchar * const lCase1Input[] = { "christmas", "lunch", "boxing", "new-years-eve", NULL };
    static const gchar * const lCase1Expected[] = { "christmas", "lunch", "boxing", "new-years-eve", NULL };
    static const gchar * const lCase2Input[] = { "airport", "candle", "christmas", "santa", "lunch", NULL };
    static const gchar * const lCase2Expected[] = { "airport", "candle", "christmas", "santa", "lunch", NULL };
    static const gchar * const lCase3Input[] = { "christmas", "bike", "santa", "lunch", NULL };
    static const gchar * const lCase3Expected[] = { "christmas", "bike", "santa", "lunch", NULL };
    static const gchar * const lCase4Input[] = { "christmas", "santa", "lunch", NULL };
    static const gchar * const lCase4Expected[] = { "santa", "lunch", NULL };
    static const gchar * const lCase5Input[] = { "candle", "christmas", "santa", NULL };
    static const gchar * const lCase5Expected[] = { "candle", NULL };
    static const gchar * const lCase6Input[] = { "expired", "ongoing", NULL };
    static const gchar * const lCase6Expected[] = { "ongoing", NULL };
    static const gchar * const lCase7Input[] = { "christmas", "lunch", NULL };
    static const gchar * const lCase7Expected[] = { "christmas", "lunch", NULL };
    static const gchar * const lCase8Input[] = { NULL };
    static const gchar * const lCase8Expected[] = { NULL };
    static const gchar * const lCase9Input[] = { "christmas", "bike", "santa", "lunch", NULL };
    static const gchar * const lCase9Expected[] = { NULL };
    static const TestMenuAppointmentCase lCases[] =
    {
        { "presentation order: full-day and part-day events remain chronological", 25, 6, 0, 0, lCase1Input, lCase1Expected, 5 },
        { "presentation order: part-day events are chronological", 24, 0, 0, 0, lCase2Input, lCase2Expected, 5 },
        { "presentation order: equal start and end times are alphabetical", 25, 0, 0, 0, lCase3Input, lCase3Expected, 5 },
        { "culling priority: today's part-day events outrank full-day events", 25, 1, 0, 0, lCase4Input, lCase4Expected, 2 },
        { "culling priority: later today outranks tomorrow's events", 24, 0, 0, 0, lCase5Input, lCase5Expected, 1 },
        { "filtering: events that ended before now are excluded", 25, 1, 0, 30, lCase6Input, lCase6Expected, 5 },
        { "edge case: fewer events than the maximum", 24, 0, 0, 0, lCase7Input, lCase7Expected, 5 },
        { "edge case: no events", 24, 0, 0, 0, lCase8Input, lCase8Expected, 5 },
        { "edge case: zero maximum events", 24, 0, 0, 0, lCase9Input, lCase9Expected, 0 }
    };

    GTimeZone *pTimezone = g_time_zone_new_utc ();
    GPtrArray *pPool = test_appointment_array_new ();

    for (guint nIndex = 0; nIndex < G_N_ELEMENTS (lDefinitions); nIndex++)
        g_ptr_array_add (pPool, test_menu_appointment_new (pTimezone, &lDefinitions[nIndex]));

    for (guint nIndex = 0; nIndex < G_N_ELEMENTS (lCases); nIndex++)
    {
        const gchar * const *lInput = lCases[nIndex].input_uids;
        const gchar * const *lExpected = lCases[nIndex].expected_uids;
        GDateTime *pNow = g_date_time_new (pTimezone, 2016, 12, lCases[nIndex].nDay,
                                           lCases[nIndex].nHour, lCases[nIndex].nMinute, lCases[nIndex].pSecond);
        GPtrArray *pInput = test_menu_appointments_from_uids (pPool, lInput, FALSE);
        GPtrArray *pDisplayed = datetime_menu_get_display_appointments (pInput, pNow, lCases[nIndex].nMaxItems);

        g_test_message ("%s", lCases[nIndex].description);
        test_menu_appointments_assert_uids (pDisplayed, lExpected);
        g_ptr_array_unref (pDisplayed);
        g_ptr_array_unref (pInput);

        pInput = test_menu_appointments_from_uids (pPool, lInput, TRUE);
        pDisplayed = datetime_menu_get_display_appointments (pInput, pNow, lCases[nIndex].nMaxItems);
        test_menu_appointments_assert_uids (pDisplayed, lExpected);

        g_ptr_array_unref (pDisplayed);
        g_ptr_array_unref (pInput);
        g_date_time_unref (pNow);
    }

    g_ptr_array_unref (pPool);
    g_time_zone_unref (pTimezone);
}

typedef struct
{
    guint calls;
}
TestPlannerEngine;

static void test_planner_fetch (gpointer engine_data, GDateTime *pBegin, GDateTime *pEnd, DatetimePlannerAppointmentsReadyFunc pCallback, gpointer pUserData)
{
    TestPlannerEngine *pEngine = engine_data;
    GPtrArray *lAppointments = test_appointment_array_new ();
    Appointment *pAppointment = appointmentNew ("planner-test", NULL, "Planner", pBegin, pEnd);

    pEngine->calls++;
    g_ptr_array_add (lAppointments, pAppointment);
    pCallback (lAppointments, pUserData);
}

static gboolean test_loop_timeout (gpointer pUserData)
{
    g_main_loop_quit ((GMainLoop *) pUserData);

    return G_SOURCE_REMOVE;
}

static void test_planner_on_changed (DatetimeRangePlanner *pPlanner G_GNUC_UNUSED, gpointer pUserData)
{
    g_main_loop_quit ((GMainLoop *) pUserData);
}

static void test_planner_native (void)
{
    GMainLoop *loop = g_main_loop_new (NULL, FALSE);
    DatetimeTimezone *pTimezone = datetime_timezone_new ();
    g_object_set (pTimezone, "timezone", "America/Chicago", NULL);
    TestPlannerEngine pEngine = { 0 };
    DatetimeRangePlanner *pPlanner = datetime_range_planner_new (pTimezone, test_planner_fetch, &pEngine, NULL);
    GDateTime *pBegin = g_date_time_new_utc (2026, 12, 22, 0, 0, 0);
    GDateTime *pEnd = g_date_time_new_utc (2026, 12, 23, 0, 0, 0);
    gulong handler_id = g_signal_connect (pPlanner, "appointments-changed", G_CALLBACK (test_planner_on_changed), loop);
    guint timeout_id = g_timeout_add_seconds (2, test_loop_timeout, loop);

    datetime_range_planner_set_range (pPlanner, pBegin, pEnd);
    g_main_loop_run (loop);

    g_assert_cmpuint (pEngine.calls, ==, 1);
    const GPtrArray *lAppointments = datetime_range_planner_get_appointments (pPlanner);
    g_assert_nonnull (lAppointments);
    g_assert_cmpuint (lAppointments->len, ==, 1);
    g_assert_cmpstr (((Appointment *) g_ptr_array_index ((GPtrArray *) lAppointments, 0))->sUid, ==, "planner-test");

    g_source_remove (timeout_id);
    g_signal_handler_disconnect (pPlanner, handler_id);
    g_date_time_unref (pEnd);
    g_date_time_unref (pBegin);
    g_object_unref (pPlanner);
    g_object_unref (pTimezone);
    g_main_loop_unref (loop);
}

static void test_locations_on_items_changed (GObject *pObject G_GNUC_UNUSED, GParamSpec *pParamSpec G_GNUC_UNUSED, gpointer pUserData)
{
    guint *pChanges = pUserData;
    (*pChanges)++;
}

static void test_locations_native (void)
{
    Settings *pSettings = settings_new ();
    DatetimeLocations *pLocations = datetime_settings_locations_new (pSettings);
    GPtrArray *pItems = NULL;
    guint nChanges = 0;
    const gchar * const lConfigured[] =
    {
        "America/Los_Angeles",
        "America/Chicago",
        "Europe/London",
        "Europe/Berlin",
        "Invalid/Timezone",
        "America/Los_Angeles",
        NULL
    };

    const gchar * const lChanged[] =
    {
        "America/Denver",
        "Europe/London",
        "Invalid/Timezone",
        NULL
    };

    pItems = datetime_locations_get_items (pLocations);
    g_assert_cmpuint (pItems->len, ==, 0);
    g_ptr_array_unref (pItems);

    g_signal_connect (pLocations, "notify::items", G_CALLBACK (test_locations_on_items_changed), &nChanges);
    g_object_set (pSettings, SETTINGS_LOCATIONS_S, (gchar **) lConfigured, NULL);
    g_assert_cmpuint (nChanges, ==, 1);

    pItems = datetime_locations_get_items (pLocations);
    g_assert_cmpuint (pItems->len, ==, 4);
    g_assert_cmpstr (datetime_location_get_timezone (g_ptr_array_index (pItems, 0)), ==, "America/Los_Angeles");
    g_assert_cmpstr (datetime_location_get_name (g_ptr_array_index (pItems, 0)), ==, "Los Angeles");
    g_assert_cmpstr (datetime_location_get_timezone (g_ptr_array_index (pItems, 1)), ==, "America/Chicago");
    g_assert_cmpstr (datetime_location_get_name (g_ptr_array_index (pItems, 1)), ==, "Chicago");
    g_assert_cmpstr (datetime_location_get_name (g_ptr_array_index (pItems, 2)), ==, "London");
    g_assert_cmpstr (datetime_location_get_name (g_ptr_array_index (pItems, 3)), ==, "Berlin");
    g_ptr_array_unref (pItems);

    g_object_set (pSettings, SETTINGS_LOCATIONS_S, (gchar **) lChanged, NULL);
    g_assert_cmpuint (nChanges, ==, 2);

    pItems = datetime_locations_get_items (pLocations);
    g_assert_cmpuint (pItems->len, ==, 2);
    g_assert_cmpstr (datetime_location_get_name (g_ptr_array_index (pItems, 0)), ==, "Denver");
    g_assert_cmpstr (datetime_location_get_name (g_ptr_array_index (pItems, 1)), ==, "London");
    g_ptr_array_unref (pItems);

    const gchar * const lEmpty[] = { NULL };
    g_object_set (pSettings, SETTINGS_LOCATIONS_S, (gchar **) lEmpty, NULL);
    g_assert_cmpuint (nChanges, ==, 3);

    pItems = datetime_locations_get_items (pLocations);
    g_assert_cmpuint (pItems->len, ==, 0);
    g_ptr_array_unref (pItems);

    g_object_unref (pLocations);
    g_object_unref (pSettings);
}

static void test_formatter_assert_relative (DatetimeFormatter *pFormatter, TestModel *model, GDateTime *pNow, GDateTime *then_begin, GDateTime *then_end, const gchar *expected)
{
    gchar *sFormat = NULL;

    g_clear_pointer (&model->pNow, g_date_time_unref);
    model->pNow = g_date_time_ref (pNow);
    sFormat = datetime_formatter_get_relative_format (pFormatter, then_begin, then_end);
    g_assert_cmpstr (sFormat, ==, expected);
    g_free (sFormat);
}

static void test_formatter_run_relative_cases (gboolean twelve_hour)
{
    TestModel *pModel = test_model_new ();
    DatetimeFormatter *pFormatter = test_formatter_new (pModel);
    GTimeZone *pTimezone = g_time_zone_new_utc ();
    GDateTime *pNow = g_date_time_new (pTimezone, 2020, 10, 31, 18, 30, 59);
    GDateTime *lThen[6] = { NULL };
    const gchar * const lExpected12[] =
    {
        "%l:%M %p", "%l:%M %p", "Tomorrow %l:%M %p",
        "%a %l:%M %p", "%a %l:%M %p", "%a %d %b %l:%M %p"
    };
    const gchar * const lExpected24[] =
    {
        "%H:%M", "%H:%M", "Tomorrow %H:%M",
        "%a %H:%M", "%a %H:%M", "%a %d %b %H:%M"
    };
    const gchar * const *lExpected = twelve_hour ? lExpected12 : lExpected24;

    lThen[0] = g_date_time_ref (pNow);
    lThen[1] = g_date_time_add_hours (pNow, 1);
    lThen[2] = g_date_time_add_days (pNow, 1);
    lThen[3] = g_date_time_add_days (pNow, 2);
    lThen[4] = g_date_time_add_days (pNow, 6);
    lThen[5] = g_date_time_add_days (pNow, 7);

    for (guint nIndex = 0; nIndex < G_N_ELEMENTS (lThen); nIndex++)
        test_formatter_assert_relative (pFormatter, pModel, pNow, lThen[nIndex], NULL, lExpected[nIndex]);

    for (guint nIndex = 0; nIndex < G_N_ELEMENTS (lThen); nIndex++)
        g_date_time_unref (lThen[nIndex]);

    g_date_time_unref (pNow);
    g_time_zone_unref (pTimezone);
    g_object_unref (pFormatter);
    test_model_free (pModel);
}

static void test_formatter_run_event_cases (gboolean twelve_hour G_GNUC_UNUSED)
{
    TestModel *pModel = test_model_new ();
    DatetimeFormatter *pFormatter = test_formatter_new (pModel);
    GTimeZone *pTimezone = g_time_zone_new_utc ();
    GDateTime *pNow = g_date_time_new (pTimezone, 2013, 1, 1, 13, 0, 0);
    GDateTime *pTomorrow = g_date_time_add_days (pNow, 1);
    GDateTime *pDayAfter = g_date_time_add_days (pTomorrow, 1);
    test_formatter_assert_relative (pFormatter, pModel, pNow, pNow, pDayAfter, "Today");
    test_formatter_assert_relative (pFormatter, pModel, pNow, pTomorrow, pDayAfter, "Tomorrow");

    g_date_time_unref (pDayAfter);
    g_date_time_unref (pTomorrow);
    g_date_time_unref (pNow);
    g_time_zone_unref (pTimezone);
    g_object_unref (pFormatter);
    test_model_free (pModel);
}

static void test_formatter_header_format (void)
{
    TestModel *pModel = test_model_new ();
    DatetimeFormatter *pFormatter = test_formatter_new (pModel);
    gchar *sFormat = NULL;

    g_object_get (pModel->pSettings, SETTINGS_CUSTOM_TIME_FORMAT_S, &sFormat, NULL);
    g_assert_cmpstr (sFormat, ==, "");
    g_clear_pointer (&sFormat, g_free);

    g_object_set (pModel->pSettings,
                  SETTINGS_TIME_FORMAT_S, TIME_FORMAT_MODE_24_HOUR,
                  SETTINGS_SHOW_DAY_S, TRUE,
                  SETTINGS_SHOW_DATE_S, TRUE,
                  SETTINGS_SHOW_YEAR_S, TRUE,
                  SETTINGS_SHOW_SECONDS_S, TRUE,
                  SETTINGS_CUSTOM_TIME_FORMAT_S, "%Y-%m-%d %H:%M:%S",
                  NULL);

    g_object_get (pFormatter, "header-format", &sFormat, NULL);
    g_assert_cmpstr (sFormat, ==, "%Y-%m-%d %H:%M:%S");
    g_free (sFormat);

    g_object_set (pModel->pSettings, SETTINGS_CUSTOM_TIME_FORMAT_S, "", NULL);

    g_object_get (pFormatter, "header-format", &sFormat, NULL);
    g_assert_cmpstr (sFormat, ==, "%a, %b %e %Y %H:%M:%S");
    g_free (sFormat);

    g_object_unref (pFormatter);
    test_model_free (pModel);
}

static void test_formatter_relative_times (void)
{
    gchar *sOriginalLocale = g_strdup (setlocale (LC_TIME, NULL));

    if (setlocale (LC_TIME, "C") != NULL)
    {
        test_formatter_run_relative_cases (FALSE);
        test_formatter_run_event_cases (FALSE);
    }

    if (setlocale (LC_TIME, "en_US.UTF-8") != NULL)
    {
        test_formatter_run_relative_cases (TRUE);
        test_formatter_run_event_cases (TRUE);
    }
    else
        g_test_message ("en_US.UTF-8 is unavailable; skipping 12-hour locale cases");

    if (sOriginalLocale != NULL)
        setlocale (LC_TIME, sOriginalLocale);

    g_free (sOriginalLocale);
}

static void test_actions_native (void)
{
    TestModel *model = test_model_new ();
    Actions *pActions = test_actions_new (model);
    GActionGroup *group = actionsGetActionGroup (pActions);
    static const gchar *names[] =
    {
        "calendar",
        "set-location",
        "open-appointment",
        "open-calendar-app",
        "open-settings-app"
    };

    for (guint index = 0; index < G_N_ELEMENTS (names); index++)
        g_assert_true (g_action_group_has_action (group, names[index]));

    g_action_group_activate_action (group, "open-settings-app", NULL);
    g_assert_cmpuint (model->history->len, ==, 1);
    g_assert_cmpint (g_array_index (model->history, TestAction, 0), ==, TEST_ACTION_OPEN_SETTINGS);

    g_array_set_size (model->history, 0);
    GDateTime *appointment_begin = g_date_time_new_utc (2026, 12, 23, 9, 0, 0);
    GDateTime *appointment_end = g_date_time_new_utc (2026, 12, 23, 10, 0, 0);
    Appointment *pAppointment = test_appointment_new ("action-appointment", NULL, "Action appointment",
                                                               appointment_begin, appointment_end);
    g_ptr_array_add (model->upcoming_appointments, pAppointment);
    g_action_group_activate_action (group,
                                    "open-appointment",
                                    g_variant_new ("(sx)", "action-appointment", g_date_time_to_unix (appointment_begin)));
    g_assert_cmpuint (model->history->len, ==, 1);
    g_assert_cmpint (g_array_index (model->history, TestAction, 0), ==, TEST_ACTION_OPEN_APPOINTMENT);
    g_assert_true (appointmentEqual (model->last_appointment, pAppointment));
    g_assert_cmpint (g_date_time_compare (model->last_date, appointment_begin), ==, 0);

    g_array_set_size (model->history, 0);
    g_action_group_activate_action (group,
                                    "open-appointment",
                                    g_variant_new ("(sx)", "unknown-appointment", g_date_time_to_unix (appointment_begin)));
    g_assert_cmpuint (model->history->len, ==, 0);

    g_date_time_unref (appointment_end);
    g_date_time_unref (appointment_begin);

    GDateTime *pDate = g_date_time_new_utc (2026, 12, 22, 10, 20, 30);
    g_action_group_activate_action (group, "open-calendar-app", g_variant_new_int64 (g_date_time_to_unix (pDate)));
    g_assert_cmpuint (model->history->len, ==, 1);
    g_assert_cmpint (g_array_index (model->history, TestAction, 0), ==, TEST_ACTION_OPEN_CALENDAR);
    g_assert_cmpint (g_date_time_compare (model->last_date, pDate), ==, 0);

    g_array_set_size (model->history, 0);
    g_action_group_activate_action (group, "set-location", g_variant_new_string ("America/Chicago"));
    g_assert_cmpuint (model->history->len, ==, 1);
    g_assert_cmpint (g_array_index (model->history, TestAction, 0), ==, TEST_ACTION_SET_LOCATION);
    g_assert_cmpstr (model->last_timezone, ==, "America/Chicago");

    g_date_time_unref (pDate);
    g_object_unref (pActions);
    test_model_free (model);
}

static void test_actions_calendar_state (void)
{
    TestModel *model = test_model_new ();
    Actions *pActions = test_actions_new (model);
    GActionGroup *group = actionsGetActionGroup (pActions);
    GVariant *state = g_action_group_get_action_state (group, "calendar");
    GVariant *pValue = NULL;

    g_assert_nonnull (state);
    pValue = g_variant_lookup_value (state, "appointment-days", G_VARIANT_TYPE ("ai"));
    g_assert_nonnull (pValue);
    g_assert_cmpuint (g_variant_n_children (pValue), ==, 0);
    g_variant_unref (pValue);
    pValue = g_variant_lookup_value (state, "show-week-numbers", G_VARIANT_TYPE_BOOLEAN);
    g_assert_nonnull (pValue);
    g_assert_false (g_variant_get_boolean (pValue));
    g_variant_unref (pValue);
    g_variant_unref (state);

    GTimeZone *pTimezone = g_time_zone_new_utc ();
    GDateTime *nMonth = g_date_time_new (pTimezone, 2026, 12, 1, 0, 0, 0);
    GDateTime *first_begin = g_date_time_new (pTimezone, 2026, 12, 23, 9, 0, 0);
    GDateTime *first_end = g_date_time_new (pTimezone, 2026, 12, 23, 10, 0, 0);
    GDateTime *second_begin = g_date_time_new (pTimezone, 2026, 12, 29, 9, 0, 0);
    GDateTime *second_end = g_date_time_new (pTimezone, 2026, 12, 29, 10, 0, 0);

    g_clear_pointer (&model->calendar_month, g_date_time_unref);
    model->calendar_month = g_date_time_ref (nMonth);
    g_ptr_array_add (model->calendar_appointments,
                     test_appointment_new ("calendar-first", NULL, "First", first_begin, first_end));
    g_ptr_array_add (model->calendar_appointments,
                     test_appointment_new ("calendar-second", NULL, "Second", second_begin, second_end));
    actionsUpdateCalendarState (pActions);

    state = g_action_group_get_action_state (group, "calendar");
    pValue = g_variant_lookup_value (state, "appointment-days", G_VARIANT_TYPE ("ai"));
    g_assert_nonnull (pValue);
    g_assert_cmpuint (g_variant_n_children (pValue), ==, 2);
    gint nDay = 0;
    g_variant_get_child (pValue, 0, "i", &nDay);
    g_assert_cmpint (nDay, ==, 23);
    g_variant_get_child (pValue, 1, "i", &nDay);
    g_assert_cmpint (nDay, ==, 29);
    g_variant_unref (pValue);

    pValue = g_variant_lookup_value (state, "calendar-day", G_VARIANT_TYPE_INT64);
    g_assert_nonnull (pValue);
    g_assert_cmpint (g_variant_get_int64 (pValue), ==, g_date_time_to_unix (nMonth));
    g_variant_unref (pValue);
    g_variant_unref (state);

    g_object_set (model->pSettings, SETTINGS_SHOW_WEEK_NUMBERS_S, TRUE, NULL);
    state = g_action_group_get_action_state (group, "calendar");
    pValue = g_variant_lookup_value (state, "show-week-numbers", G_VARIANT_TYPE_BOOLEAN);
    g_assert_nonnull (pValue);
    g_assert_true (g_variant_get_boolean (pValue));
    g_variant_unref (pValue);
    g_variant_unref (state);

    g_date_time_unref (second_end);
    g_date_time_unref (second_begin);
    g_date_time_unref (first_end);
    g_date_time_unref (first_begin);
    g_date_time_unref (nMonth);
    g_time_zone_unref (pTimezone);
    g_object_unref (pActions);
    test_model_free (model);
}

static void test_menu_assert_appointment_item (GMenuModel *section, gint index, const gchar *sSummary, const gchar *sColor, const gchar *sUid, GDateTime *pBegin)
{
    gchar *pValue = NULL;
    GVariant *target = NULL;

    g_assert_true (g_menu_model_get_item_attribute (section, index, G_MENU_ATTRIBUTE_LABEL, "s", &pValue));
    g_assert_cmpstr (pValue, ==, sSummary);
    g_free (pValue);
    pValue = NULL;

    g_assert_true (g_menu_model_get_item_attribute (section, index, "x-ayatana-type", "s", &pValue));
    g_assert_cmpstr (pValue, ==, "org.ayatana.indicator.appointment");
    g_free (pValue);
    pValue = NULL;

    g_assert_true (g_menu_model_get_item_attribute (section, index, "x-ayatana-time-format", "s", &pValue));
    g_assert_nonnull (pValue);
    g_assert_cmpstr (pValue, !=, "");
    g_free (pValue);
    pValue = NULL;

    if (sColor != NULL)
    {
        g_assert_true (g_menu_model_get_item_attribute (section, index, "x-ayatana-color", "s", &pValue));
        g_assert_cmpstr (pValue, ==, sColor);
        g_free (pValue);
        pValue = NULL;
    }
    else
        g_assert_false (g_menu_model_get_item_attribute (section, index, "x-ayatana-color", "s", &pValue));

    g_assert_true (g_menu_model_get_item_attribute (section, index, G_MENU_ATTRIBUTE_ACTION, "s", &pValue));
    g_assert_cmpstr (pValue, ==, "indicator.open-appointment");
    g_free (pValue);

    target = g_menu_model_get_item_attribute_value (section, index, G_MENU_ATTRIBUTE_TARGET, G_VARIANT_TYPE ("(sx)"));
    g_assert_nonnull (target);
    const gchar *target_uid = NULL;
    gint64 target_time = 0;
    g_variant_get (target, "(&sx)", &target_uid, &target_time);
    g_assert_cmpstr (target_uid, ==, sUid);
    g_assert_cmpint (target_time, ==, g_date_time_to_unix (pBegin));
    g_variant_unref (target);
}

static void test_menu_assert_locations (GMenuModel *section, const GPtrArray *pLocations)
{
    g_assert_cmpint (g_menu_model_get_n_items (section), ==, pLocations->len);

    for (guint index = 0; index < pLocations->len; index++)
    {
        DatetimeLocation *pLocation = g_ptr_array_index ((GPtrArray *) pLocations, index);
        gchar *pValue = NULL;

        g_assert_true (g_menu_model_get_item_attribute (section, index, G_MENU_ATTRIBUTE_LABEL, "s", &pValue));
        g_assert_cmpstr (pValue, ==, datetime_location_get_name (pLocation));
        g_free (pValue);
        pValue = NULL;

        g_assert_true (g_menu_model_get_item_attribute (section, index, G_MENU_ATTRIBUTE_ACTION, "s", &pValue));
        g_assert_cmpstr (pValue, ==, "indicator.set-location");
        g_free (pValue);

        GVariant *pTarget = g_menu_model_get_item_attribute_value (section, index, G_MENU_ATTRIBUTE_TARGET, G_VARIANT_TYPE_STRING);
        g_assert_nonnull (pTarget);
        g_assert_cmpstr (g_variant_get_string (pTarget, NULL), ==, datetime_location_get_timezone (pLocation));
        g_variant_unref (pTarget);

        g_assert_true (g_menu_model_get_item_attribute (section, index, "x-ayatana-type", "s", &pValue));
        g_assert_cmpstr (pValue, ==, "org.ayatana.indicator.location");
        g_free (pValue);
        pValue = NULL;

        g_assert_true (g_menu_model_get_item_attribute (section, index, "x-ayatana-timezone", "s", &pValue));
        g_assert_cmpstr (pValue, ==, datetime_location_get_timezone (pLocation));
        g_free (pValue);
        pValue = NULL;

        g_assert_true (g_menu_model_get_item_attribute (section, index, "x-ayatana-time-format", "s", &pValue));
        g_assert_nonnull (pValue);
        g_assert_true (strchr (pValue, '%') != NULL);
        g_free (pValue);
    }
}

static void test_menu_models_native (void)
{
    TestModel *pModel = test_model_new ();
    DatetimeFormatter *pFormatter = test_formatter_new (pModel);
    GDateTime *pAppointmentDay = g_date_time_add_days (pModel->pNow, 2);
    GDateTime *pAppointmentBegin = g_date_time_add_hours (pAppointmentDay, 9);
    GDateTime *pAppointmentEnd = g_date_time_add_hours (pAppointmentBegin, 1);

    g_ptr_array_add (pModel->upcoming_appointments,
                     test_appointment_new ("menu-example", "#ff0000", "Example appointment",
                                           pAppointmentBegin, pAppointmentEnd));
    g_ptr_array_add (pModel->upcoming_appointments,
                     test_appointment_new ("menu-second", NULL, "Second appointment",
                                           pAppointmentBegin, pAppointmentEnd));
    g_ptr_array_add (pModel->pLocations, datetime_location_new ("America/Chicago", "Dallas"));
    g_ptr_array_add (pModel->pLocations, datetime_location_new ("America/Phoenix", "Phoenix"));

    for (guint nGreeterMode = 0; nGreeterMode < 2; nGreeterMode++)
    {
        gboolean bGreeter = nGreeterMode != 0;
        gchar *sValue = NULL;
        DatetimeMenu *pMenu = test_menu_new (pModel, pFormatter, bGreeter);
        GMenuModel *pMenuModel = datetime_menu_get_model (pMenu);
        GMenuModel *pSection = NULL;

        g_assert_nonnull (pMenuModel);
        g_assert_cmpint (g_menu_model_get_n_items (pMenuModel), ==,
                         bGreeter ? 1 : DATETIME_MENU_SECTION_COUNT);

        pSection = g_menu_model_get_item_link (pMenuModel, 0, G_MENU_LINK_SECTION);
        g_assert_nonnull (pSection);
        g_assert_cmpint (g_menu_model_get_n_items (pSection), ==, 2);
        g_assert_true (g_menu_model_get_item_attribute (pSection, 0, G_MENU_ATTRIBUTE_LABEL, "s", &sValue));
        gchar *sExpectedDate = g_date_time_format (pModel->pNow, "%A, %e %B %Y");
        g_assert_cmpstr (sValue, ==, sExpectedDate);
        g_free (sExpectedDate);
        g_free (sValue);
        sValue = NULL;

        if (!bGreeter)
        {
            g_assert_true (g_menu_model_get_item_attribute (pSection, 0, G_MENU_ATTRIBUTE_ACTION, "s", &sValue));
            g_assert_cmpstr (sValue, ==, "indicator.open-calendar-app");
            g_free (sValue);
            sValue = NULL;
        }
        else
            g_assert_false (g_menu_model_get_item_attribute (pSection, 0, G_MENU_ATTRIBUTE_ACTION, "s", &sValue));

        g_assert_true (g_menu_model_get_item_attribute (pSection, 1, "x-ayatana-type", "s", &sValue));
        g_assert_cmpstr (sValue, ==, "org.ayatana.indicator.calendar");
        g_free (sValue);
        sValue = NULL;
        g_assert_true (g_menu_model_get_item_attribute (pSection, 1, G_MENU_ATTRIBUTE_ACTION, "s", &sValue));
        g_assert_cmpstr (sValue, ==, "indicator.calendar");
        g_free (sValue);
        sValue = NULL;

        if (!bGreeter)
        {
            g_assert_true (g_menu_model_get_item_attribute (pSection, 1, "activation-action", "s", &sValue));
            g_assert_cmpstr (sValue, ==, "indicator.open-calendar-app");
            g_free (sValue);
        }
        else
            g_assert_false (g_menu_model_get_item_attribute (pSection, 1, "activation-action", "s", &sValue));
        g_object_unref (pSection);

        GDateTime *pUpdatedNow = g_date_time_add_days (pModel->pNow, 1);
        g_clear_pointer (&pModel->pNow, g_date_time_unref);
        pModel->pNow = pUpdatedNow;
        datetime_menu_update_clock_date (pMenu);
        pSection = g_menu_model_get_item_link (pMenuModel, 0, G_MENU_LINK_SECTION);
        g_assert_true (g_menu_model_get_item_attribute (pSection, 0, G_MENU_ATTRIBUTE_LABEL, "s", &sValue));
        sExpectedDate = g_date_time_format (pModel->pNow, "%A, %e %B %Y");
        g_assert_cmpstr (sValue, ==, sExpectedDate);
        g_free (sExpectedDate);
        g_free (sValue);
        g_object_unref (pSection);

        if (!bGreeter)
        {
            pSection = g_menu_model_get_item_link (pMenuModel, DATETIME_MENU_SECTION_APPOINTMENTS, G_MENU_LINK_SECTION);
            g_assert_cmpint (g_menu_model_get_n_items (pSection), ==, 3);
            test_menu_assert_appointment_item (pSection, 0, "Example appointment", "#ff0000", "menu-example", pAppointmentBegin);
            test_menu_assert_appointment_item (pSection, 1, "Second appointment", NULL, "menu-second", pAppointmentBegin);
            g_assert_true (g_menu_model_get_item_attribute (pSection, 2, G_MENU_ATTRIBUTE_ACTION, "s", &sValue));
            g_assert_cmpstr (sValue, ==, "indicator.open-calendar-app");
            g_free (sValue);
            g_object_unref (pSection);

            pSection = g_menu_model_get_item_link (pMenuModel, DATETIME_MENU_SECTION_LOCATIONS, G_MENU_LINK_SECTION);
            test_menu_assert_locations (pSection, pModel->pLocations);
            g_object_unref (pSection);

            g_ptr_array_set_size (pModel->pLocations, 0);
            datetime_menu_update_locations (pMenu);
            g_assert_cmpint (g_menu_model_get_n_items (pMenuModel), ==, DATETIME_MENU_SECTION_COUNT - 1);
            pSection = g_menu_model_get_item_link (pMenuModel, DATETIME_MENU_SECTION_SETTINGS - 1, G_MENU_LINK_SECTION);
            g_assert_nonnull (pSection);
            g_object_unref (pSection);

            g_ptr_array_add (pModel->pLocations, datetime_location_new ("America/Chicago", "Dallas"));
            g_ptr_array_add (pModel->pLocations, datetime_location_new ("America/Phoenix", "Phoenix"));
            datetime_menu_update_locations (pMenu);
            g_assert_cmpint (g_menu_model_get_n_items (pMenuModel), ==, DATETIME_MENU_SECTION_COUNT);
            pSection = g_menu_model_get_item_link (pMenuModel, DATETIME_MENU_SECTION_LOCATIONS, G_MENU_LINK_SECTION);
            test_menu_assert_locations (pSection, pModel->pLocations);
            g_object_unref (pSection);

            g_ptr_array_remove_index (pModel->pLocations, 1);
            datetime_menu_update_locations (pMenu);
            pSection = g_menu_model_get_item_link (pMenuModel, DATETIME_MENU_SECTION_LOCATIONS, G_MENU_LINK_SECTION);
            test_menu_assert_locations (pSection, pModel->pLocations);
            g_object_unref (pSection);

            pSection = g_menu_model_get_item_link (pMenuModel, DATETIME_MENU_SECTION_SETTINGS, G_MENU_LINK_SECTION);
            g_assert_cmpint (g_menu_model_get_n_items (pSection), ==, 1);
            g_assert_true (g_menu_model_get_item_attribute (pSection, 0, G_MENU_ATTRIBUTE_ACTION, "s", &sValue));
            g_assert_cmpstr (sValue, ==, "indicator.open-settings-app");
            g_free (sValue);
            g_object_unref (pSection);
        }

        g_object_unref (pMenu);
    }

    g_date_time_unref (pAppointmentEnd);
    g_date_time_unref (pAppointmentBegin);
    g_date_time_unref (pAppointmentDay);
    g_object_unref (pFormatter);
    test_model_free (pModel);
}

typedef struct
{
    gchar *pTimezone;
} TimedatedMock;

static const gchar timedated_xml[] =
    "<node>"
    " <interface name='org.freedesktop.timedate1'>"
    "  <method name='SetTimezone'>"
    "   <arg type='s' direction='in'/>"
    "   <arg type='b' direction='in'/>"
    "  </method>"
    "  <property name='Timezone' type='s' access='read'/>"
    " </interface>"
    "</node>";

static void timedated_mock_method_call (GDBusConnection *pConnection, const gchar *sSender G_GNUC_UNUSED, const gchar *sObjectPath G_GNUC_UNUSED, const gchar *sInterfaceName G_GNUC_UNUSED, const gchar *sMethodName, GVariant *pParameters, GDBusMethodInvocation *invocation, gpointer pUserData)
{
    TimedatedMock *mock = pUserData;

    if (g_str_equal (sMethodName, "SetTimezone"))
    {
        const gchar *pTimezone = NULL;
        gboolean bInteractive G_GNUC_UNUSED = FALSE;
        g_variant_get (pParameters, "(&sb)", &pTimezone, &bInteractive);

        g_free (mock->pTimezone);
        mock->pTimezone = g_strdup (pTimezone);
        g_dbus_method_invocation_return_value (invocation, g_variant_new ("()"));

        GVariantBuilder changed;
        GVariantBuilder invalidated;
        g_variant_builder_init (&changed, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add (&changed, "{sv}", "Timezone", g_variant_new_string (mock->pTimezone));
        g_variant_builder_init (&invalidated, G_VARIANT_TYPE_STRING_ARRAY);
        g_dbus_connection_emit_signal (pConnection,
                                       NULL,
                                       BUS_TIMEDATE1_ADDR,
                                       BUS_PROPERTIES_IFACE,
                                       BUS_PROPERTIES_SIGNAL_CHANGED,
                                       g_variant_new ("(s@a{sv}@as)",
                                                      BUS_TIMEDATE1_IFACE,
                                                      g_variant_builder_end (&changed),
                                                      g_variant_builder_end (&invalidated)),
                                       NULL);
    }
    else
    {
        g_dbus_method_invocation_return_error (invocation,
                                               G_DBUS_ERROR,
                                               G_DBUS_ERROR_UNKNOWN_METHOD,
                                               "Unknown timedate1 method: %s",
                                               sMethodName);
    }
}

static GVariant* timedated_mock_get_property (GDBusConnection *pConnection G_GNUC_UNUSED, const gchar *sSender G_GNUC_UNUSED, const gchar *sObjectPath G_GNUC_UNUSED, const gchar *sInterfaceName G_GNUC_UNUSED, const gchar *property_name, GError **pError G_GNUC_UNUSED, gpointer pUserData)
{
    TimedatedMock *mock = pUserData;

    if (g_str_equal (property_name, "Timezone"))
        return g_variant_new_string (mock->pTimezone);

    return NULL;
}

static const GDBusInterfaceVTable timedated_mock_vtable =
{
    timedated_mock_method_call,
    timedated_mock_get_property,
    NULL,
    {0}
};

typedef struct
{
    GDBusConnection *pConnection;
    GDBusNodeInfo *node_info;
    TimedatedMock state;
    guint registration_id;
    guint owner_id;
}
TimedatedMockService;

static void timedated_mock_service_start (TimedatedMockService *service, GDBusConnection *pConnection, const gchar *pTimezone)
{
    GError *pError = NULL;

    service->pConnection = g_object_ref (pConnection);
    service->node_info = g_dbus_node_info_new_for_xml (timedated_xml, &pError);
    g_assert_no_error (pError);
    service->state.pTimezone = g_strdup (pTimezone);

    GDBusInterfaceInfo *interface_info = g_dbus_node_info_lookup_interface (service->node_info, BUS_TIMEDATE1_IFACE);
    service->registration_id = g_dbus_connection_register_object (pConnection,
                                                                    BUS_TIMEDATE1_ADDR,
                                                                    interface_info,
                                                                    &timedated_mock_vtable,
                                                                    &service->state,
                                                                    NULL,
                                                                    &pError);
    g_assert_no_error (pError);
    g_assert_cmpuint (service->registration_id, !=, 0);
    service->owner_id = g_bus_own_name_on_connection (pConnection,
                                                       BUS_TIMEDATE1_BUSNAME,
                                                       G_BUS_NAME_OWNER_FLAGS_NONE,
                                                       NULL,
                                                       NULL,
                                                       NULL,
                                                       NULL);
    g_assert_true (test_wait_for_name (pConnection, BUS_TIMEDATE1_BUSNAME, 1000));
}

static void timedated_mock_service_stop (TimedatedMockService *service)
{
    if (service->owner_id != 0)
        g_bus_unown_name (service->owner_id);

    if (service->registration_id != 0)
        g_dbus_connection_unregister_object (service->pConnection, service->registration_id);
    g_clear_pointer (&service->node_info, g_dbus_node_info_unref);
    g_clear_pointer (&service->state.pTimezone, g_free);
    g_clear_object (&service->pConnection);
    memset (service, 0, sizeof (*service));
}

static gboolean test_timedated_mock_timezone_changed (gpointer pUserData)
{
    TimedatedMockService *pService = pUserData;

    return g_strcmp0 (pService->state.pTimezone, "America/Chicago") == 0;
}

static void test_actions_set_location_live (void)
{
    TimedatedMockService service = { 0 };
    GMainLoop *loop = g_main_loop_new (NULL, FALSE);

    timedated_mock_service_start (&service, g_test_bus.system_bus, "Etc/Utc");
    actionsSetLocation ("America/Chicago");

    g_assert_true (test_wait_until (loop, test_timedated_mock_timezone_changed, &service, 3000));
    g_assert_cmpstr (service.state.pTimezone, ==, "America/Chicago");

    timedated_mock_service_stop (&service);
    g_main_loop_unref (loop);
}

typedef struct
{
    gboolean completed;
    GVariant *reply;
    GError *pError;
}
TimedatedCall;

static void test_timedated_call_done (GObject *pSourceObject, GAsyncResult *pResult, gpointer pUserData)
{
    TimedatedCall *call = pUserData;

    call->reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (pSourceObject), pResult, &call->pError);
    call->completed = TRUE;
}

static gboolean test_timedated_call_completed (gpointer pUserData)
{
    return ((TimedatedCall *) pUserData)->completed;
}

typedef struct
{
    DatetimeTimedatedTimezone *pTimezone;
    const gchar *expected;
} TimezoneCondition;

static gboolean test_timezone_matches (gpointer pUserData)
{
    TimezoneCondition *condition = pUserData;
    gchar *pTimezone = NULL;

    g_object_get (condition->pTimezone, "timezone", &pTimezone, NULL);
    gboolean matches = g_strcmp0 (pTimezone, condition->expected) == 0;
    g_free (pTimezone);

    return matches;
}

static void test_timedated_timezone_native (void)
{
    DatetimeTimedatedTimezone *pTimezone = datetime_timedated_timezone_new (g_test_bus.system_bus);
    GMainLoop *loop = g_main_loop_new (NULL, FALSE);
    TimezoneCondition condition = { pTimezone, "Etc/Utc" };

    g_assert_true (test_wait_until (loop, test_timezone_matches, &condition, 2000));

    TimedatedMockService service = { 0 };
    timedated_mock_service_start (&service, g_test_bus.system_bus, "America/Chicago");
    condition.expected = "America/Chicago";
    g_assert_true (test_wait_until (loop, test_timezone_matches, &condition, 3000));

    TimedatedCall call = { 0 };
    g_dbus_connection_call (g_test_bus.system_bus,
                            BUS_TIMEDATE1_BUSNAME,
                            BUS_TIMEDATE1_ADDR,
                            BUS_TIMEDATE1_IFACE,
                            BUS_TIMEDATE1_METHOD_SET_TIMEZONE,
                            g_variant_new ("(sb)", "America/Los_Angeles", FALSE),
                            G_VARIANT_TYPE_UNIT,
                            G_DBUS_CALL_FLAGS_NONE,
                            3000,
                            NULL,
                            test_timedated_call_done,
                            &call);
    g_assert_true (test_wait_until (loop, test_timedated_call_completed, &call, 3000));
    g_assert_no_error (call.pError);
    g_assert_nonnull (call.reply);
    g_clear_pointer (&call.reply, g_variant_unref);

    condition.expected = "America/Los_Angeles";
    g_assert_true (test_wait_until (loop, test_timezone_matches, &condition, 3000));

    DatetimeTimedatedTimezone *late_timezone = datetime_timedated_timezone_new (g_test_bus.system_bus);
    TimezoneCondition late_condition = { late_timezone, "America/Los_Angeles" };
    g_assert_true (test_wait_until (loop, test_timezone_matches, &late_condition, 3000));
    g_object_unref (late_timezone);

    timedated_mock_service_stop (&service);
    g_main_loop_unref (loop);
    g_object_unref (pTimezone);
}

int main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    test_environment_init ();
    test_bus_start (&g_test_bus, FALSE);

    g_test_add_func ("/core/datetime/boundaries", test_datetime_boundaries);
    g_test_add_func ("/core/appointment/ownership", test_appointment_ownership);
    g_test_add_func ("/core/settings/properties", test_settings_properties);
    g_test_add_func ("/core/menu/display-appointments", test_menu_appointment_display);
    g_test_add_func ("/core/planner/native", test_planner_native);
    g_test_add_func ("/core/locations/native", test_locations_native);
    g_test_add_func ("/core/formatter/header-format", test_formatter_header_format);
    g_test_add_func ("/core/formatter/relative-times", test_formatter_relative_times);
    g_test_add_func ("/core/actions/native", test_actions_native);
    g_test_add_func ("/core/actions/calendar-state", test_actions_calendar_state);
    g_test_add_func ("/core/actions/set-location-live", test_actions_set_location_live);
    g_test_add_func ("/core/menu/models", test_menu_models_native);
    g_test_add_func ("/core/timezone/timedated", test_timedated_timezone_native);

    gint pResult = g_test_run ();
    test_bus_stop (&g_test_bus);

    return pResult;
}
