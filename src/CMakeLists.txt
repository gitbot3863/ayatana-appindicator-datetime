set (
    SOURCES
    utils.c
    timezone.c
    actions.c
    appointment.c
    planner.c
    clock.c
    date-time.c
    formatter.c
    locations.c
    menu.c
    settings.c
    engine-eds.c
    indicator.c
    main.c
)

add_executable (${CMAKE_PROJECT_NAME} ${SOURCES})
target_compile_definitions (${CMAKE_PROJECT_NAME} PRIVATE G_LOG_DOMAIN="${CMAKE_PROJECT_NAME}" LOCALEDIR="${CMAKE_INSTALL_FULL_LOCALEDIR}" GETTEXT_PACKAGE="${CMAKE_PROJECT_NAME}")
target_link_libraries (${CMAKE_PROJECT_NAME} PRIVATE PkgConfig::PROJECT)
install (TARGETS ${CMAKE_PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_FULL_BINDIR})
