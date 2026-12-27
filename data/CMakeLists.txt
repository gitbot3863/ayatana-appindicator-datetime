# LICENSE

install (FILES "${CMAKE_SOURCE_DIR}/LICENSE" DESTINATION "${CMAKE_INSTALL_FULL_DATADIR}/licenses/ayatana-appindicator-datetime")

# ayatana-appindicator-datetime.desktop

configure_file ("${CMAKE_CURRENT_SOURCE_DIR}/ayatana-appindicator-datetime.desktop.in" "${CMAKE_CURRENT_BINARY_DIR}/ayatana-appindicator-datetime.desktop.intl" @ONLY)
intltool_merge_translations ("ayatana-appindicator-datetime.desktop.intl" "ayatana-appindicator-datetime.desktop" ALL UTF8)
install (FILES "${CMAKE_CURRENT_BINARY_DIR}/ayatana-appindicator-datetime.desktop" DESTINATION "${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart")

# org.ayatana.appindicator.datetime.gschema.xml

add_schema ("org.ayatana.appindicator.datetime.gschema.xml")


