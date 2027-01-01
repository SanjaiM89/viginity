add_library(installer-service STATIC
    disks.cpp
    disks.h
    installerservice.cpp
    installerservice.h
    installjob.cpp
    installjob.h
    keepawake.cpp
    keepawake.h
    layout.cpp
    layout.h
    plan.cpp
    plan.h
)
target_include_directories(installer-service PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(installer-service PUBLIC installer-common)

add_executable(viginity-installer-service main.cpp)
target_link_libraries(viginity-installer-service PRIVATE installer-service)

configure_file(org.viginity.Installer.service.in org.viginity.Installer.service @ONLY)
configure_file(viginity-installer.service.in viginity-installer.service @ONLY)

install(TARGETS viginity-installer-service DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(FILES org.viginity.Installer.conf DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/system.d)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.viginity.Installer.service
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/system-services)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/viginity-installer.service DESTINATION lib/systemd/system)
install(FILES org.viginity.installer.policy DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/polkit-1/actions)
