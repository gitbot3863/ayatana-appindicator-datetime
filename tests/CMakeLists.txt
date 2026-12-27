# gschemas.compiled

add_custom_command (
    OUTPUT gschemas.compiled
    DEPENDS "${CMAKE_SOURCE_DIR}/data/org.ayatana.appindicator.datetime.gschema.xml"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/gsettings-schemas/glib-2.0/schemas"
    COMMAND cp -f "${CMAKE_SOURCE_DIR}/data/org.ayatana.appindicator.datetime.gschema.xml" "${CMAKE_CURRENT_BINARY_DIR}/gsettings-schemas/glib-2.0/schemas"
    COMMAND ${GLIB_COMPILE_SCHEMAS} "${CMAKE_CURRENT_BINARY_DIR}/gsettings-schemas/glib-2.0/schemas"
)

set_directory_properties (PROPERTIES ADDITIONAL_MAKE_CLEAN_FILES gschemas.compiled)
set_source_files_properties (gschemas.compiled PROPERTIES GENERATED TRUE)
add_custom_target (gschemas-compiled ALL DEPENDS gschemas.compiled)

set (
    TEST_CORE_SOURCES
    "${CMAKE_SOURCE_DIR}/src/actions.c"
    "${CMAKE_SOURCE_DIR}/src/appointment.c"
    "${CMAKE_SOURCE_DIR}/src/clock.c"
    "${CMAKE_SOURCE_DIR}/src/date-time.c"
    "${CMAKE_SOURCE_DIR}/src/formatter.c"
    "${CMAKE_SOURCE_DIR}/src/locations.c"
    "${CMAKE_SOURCE_DIR}/src/menu.c"
    "${CMAKE_SOURCE_DIR}/src/planner.c"
    "${CMAKE_SOURCE_DIR}/src/settings.c"
    "${CMAKE_SOURCE_DIR}/src/timezone.c"
    "${CMAKE_SOURCE_DIR}/src/utils.c"
)

set (
    TEST_CLOCK_SOURCES
    "${CMAKE_SOURCE_DIR}/src/clock.c"
    "${CMAKE_SOURCE_DIR}/src/date-time.c"
    "${CMAKE_SOURCE_DIR}/src/settings.c"
    "${CMAKE_SOURCE_DIR}/src/timezone.c"
    "${CMAKE_SOURCE_DIR}/src/utils.c"
)

function (configure_datetime_test TARGET)
    target_link_options (${TARGET} PRIVATE -no-pie)
    target_include_directories (${TARGET} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_compile_definitions (${TARGET} PRIVATE G_LOG_DOMAIN="${CMAKE_PROJECT_NAME}" LOCALEDIR="${CMAKE_INSTALL_FULL_LOCALEDIR}" GETTEXT_PACKAGE="${CMAKE_PROJECT_NAME}" SCHEMA_DIR="${CMAKE_CURRENT_BINARY_DIR}/gsettings-schemas/glib-2.0/schemas")
    target_link_libraries (${TARGET} PRIVATE PkgConfig::PROJECT)
endfunction ()

# test-eds

set (
    TEST_EDS_SOURCES
    "${CMAKE_SOURCE_DIR}/src/appointment.c"
    "${CMAKE_SOURCE_DIR}/src/date-time.c"
    "${CMAKE_SOURCE_DIR}/src/engine-eds.c"
    "${CMAKE_SOURCE_DIR}/src/planner.c"
    "${CMAKE_SOURCE_DIR}/src/settings.c"
    "${CMAKE_SOURCE_DIR}/src/timezone.c"
    "${CMAKE_SOURCE_DIR}/src/utils.c"
)

add_executable (test-eds test-eds.c test-support.c gschemas.compiled ${TEST_EDS_SOURCES})
configure_datetime_test (test-eds)
target_compile_definitions (test-eds PRIVATE EDS_CONFIG_FILE="${CMAKE_CURRENT_SOURCE_DIR}/eds-ics-config-files/.config/evolution/sources/system-proxy.source" EDS_ICS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/eds-ics-files")

set (PREVIOUS_TEST "")

function (create_eds_test TEST)
    add_test (NAME "${TEST}" COMMAND $<TARGET_FILE:test-eds> "${TEST}")
    set_tests_properties ("${TEST}" PROPERTIES TIMEOUT 90)

    if (PREVIOUS_TEST)
        set_tests_properties ("${TEST}" PROPERTIES DEPENDS "${PREVIOUS_TEST}")
    endif ()

    set (PREVIOUS_TEST "${TEST}" PARENT_SCOPE)
endfunction ()

function (create_native_test TEST)
    add_executable (${TEST} ${ARGN} gschemas.compiled)
    configure_datetime_test (${TEST})
    add_test (NAME "${TEST}" COMMAND ${TEST})

    if (PREVIOUS_TEST)
        set_tests_properties ("${TEST}" PROPERTIES DEPENDS "${PREVIOUS_TEST}")
    endif ()

    set (PREVIOUS_TEST "${TEST}" PARENT_SCOPE)
endfunction ()

create_eds_test (test-eds-ics-all-day-events)
create_eds_test (test-eds-ics-repeating-events)
create_eds_test (test-eds-ics-nonrepeating-events)
create_eds_test (test-eds-ics-repeating-valarms)
create_eds_test (test-eds-ics-missing-trigger)
create_eds_test (test-eds-ics-tzids)
create_eds_test (test-eds-ics-tzids-2)
create_eds_test (test-eds-ics-tzids-utc)
create_eds_test (test-eds-ics-non-attending-alarms)
create_eds_test (test-eds-ics-repeating-events-with-individual-change)
create_native_test (test-core test-core.c test-support.c ${TEST_CORE_SOURCES})
create_native_test (test-clock test-clock.c test-support.c ${TEST_CLOCK_SOURCES})
set_tests_properties (test-clock PROPERTIES TIMEOUT 75)
