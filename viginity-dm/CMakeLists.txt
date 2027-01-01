cmake_minimum_required(VERSION 3.22)

project(viginity-dm
    VERSION 1.0
    DESCRIPTION "Viginity display manager"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
option(BUILD_TESTING "Build the test suite" OFF)
include(CTest)

find_package(ViginityToolkit REQUIRED)
find_library(PAM_LIBRARY pam)
if(NOT PAM_LIBRARY)
    message(FATAL_ERROR "viginity-dm needs libpam")
endif()

set(DM_HELPER_PATH ${CMAKE_INSTALL_FULL_LIBEXECDIR}/viginity-dm-helper)
set(DM_SESSION_WRAPPER ${CMAKE_INSTALL_FULL_LIBEXECDIR}/viginity-dm-session)

add_library(viginity-dm-common STATIC common/wire.cpp)
target_link_libraries(viginity-dm-common PUBLIC Viginity::ToolkitBase)

add_executable(viginity-dm
    daemon/backgrounds.cpp
    daemon/config.cpp
    daemon/daemon.cpp
    daemon/greeterserver.cpp
    daemon/helperprocess.cpp
    daemon/main.cpp
    daemon/sessions.cpp
    daemon/state.cpp
    daemon/terminal.cpp
)
target_compile_definitions(viginity-dm PRIVATE
    DM_HELPER_PATH="${DM_HELPER_PATH}"
    DM_SESSION_WRAPPER="${DM_SESSION_WRAPPER}"
)
target_link_libraries(viginity-dm PRIVATE viginity-dm-common)

# No event loop and no threads: PAM modules and the session's fork run here.
add_executable(viginity-dm-helper helper/main.cpp)
target_link_libraries(viginity-dm-helper PRIVATE viginity-dm-common ${PAM_LIBRARY})

install(TARGETS viginity-dm DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS viginity-dm-helper DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(PROGRAMS data/viginity-dm-session DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(FILES data/viginity-dm.service DESTINATION /usr/lib/systemd/system)
install(FILES data/viginity-dm.pam DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/pam.d
        RENAME viginity-dm)
install(FILES data/viginity-dm-greeter.pam DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/pam.d
        RENAME viginity-dm-greeter)
install(FILES data/org.viginity.DisplayManager.conf
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/system.d)
foreach(unit pipewire.socket pipewire.service pipewire-pulse.socket pipewire-pulse.service
        wireplumber.service filter-chain.service)
    install(FILES data/no-greeter-audio.conf
            DESTINATION /usr/lib/systemd/user/${unit}.d
            RENAME viginity-dm.conf)
endforeach()

viginity_add_translations(viginity-dm SOURCES daemon helper)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
