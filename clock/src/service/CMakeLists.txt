add_library(clock-service STATIC alarmservice.cpp)
target_link_libraries(clock-service PUBLIC clock-alarm-logic)

add_executable(viginity-clock-alarms main.cpp)
target_link_libraries(viginity-clock-alarms PRIVATE clock-service)
install(TARGETS viginity-clock-alarms RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# The translated copy, which the top level's viginity_add_translations makes.
install(FILES ${CMAKE_BINARY_DIR}/viginity-clock-alarms.desktop DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart)
configure_file(org.viginity.ClockAlarms.service.in ${CMAKE_CURRENT_BINARY_DIR}/org.viginity.ClockAlarms.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.viginity.ClockAlarms.service
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
