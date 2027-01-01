cmake_minimum_required(VERSION 3.16)

project(viginity-installer VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CTest)

find_package(ViginityToolkit REQUIRED)

add_subdirectory(common)
add_subdirectory(daemon)
add_subdirectory(src)

install(FILES data/logo.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/viginity-installer)

viginity_add_translations(viginity-installer SOURCES src common
                          DESKTOP_FILES data/viginity-installer.desktop data/viginity-installer-autostart.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/viginity-installer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/viginity-installer-autostart.desktop
        DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart
        RENAME viginity-installer.desktop)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
