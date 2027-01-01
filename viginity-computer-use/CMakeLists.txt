cmake_minimum_required(VERSION 3.18)
project(viginity-computer-use VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
option(BUILD_TESTING "Build the test suite" OFF)
include(CTest)

find_package(ViginityToolkit REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(WaylandProtocols REQUIRED wayland-protocols>=1.39)
pkg_check_modules(LibPng REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(LibJpeg REQUIRED IMPORTED_TARGET libjpeg)
pkg_check_modules(IcuUc REQUIRED IMPORTED_TARGET icu-uc)
pkg_get_variable(WAYLAND_PROTOCOLS_DATADIR wayland-protocols pkgdatadir)
pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)

set(PROTOCOL_DIR ${CMAKE_BINARY_DIR}/wayland-protocols)
file(MAKE_DIRECTORY ${PROTOCOL_DIR})

function(computer_use_wayland_protocol target name xml)
    add_custom_command(OUTPUT ${PROTOCOL_DIR}/${name}-protocol.c
        COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${PROTOCOL_DIR}/${name}-protocol.c
        DEPENDS ${xml} VERBATIM)
    add_custom_command(OUTPUT ${PROTOCOL_DIR}/${name}-client-protocol.h
        COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${PROTOCOL_DIR}/${name}-client-protocol.h
        DEPENDS ${xml} VERBATIM)
    target_sources(${target} PRIVATE
        ${PROTOCOL_DIR}/${name}-protocol.c
        ${PROTOCOL_DIR}/${name}-client-protocol.h)
endfunction()

add_library(viginity-computer-use-core STATIC
    src/apps.cpp
    src/apps.h
    src/desktop.cpp
    src/desktop.h
    src/image.cpp
    src/image.h
    src/keys.cpp
    src/keys.h
    src/result.h
    src/server.cpp
    src/server.h
    src/session.cpp
    src/session.h
    src/shortcuts.cpp
    src/shortcuts.h
    src/tools.cpp
    src/tools.h
)

computer_use_wayland_protocol(viginity-computer-use-core
    viginity-computer-control-v1
    ${CMAKE_CURRENT_SOURCE_DIR}/protocols/viginity-computer-control-v1.xml)
computer_use_wayland_protocol(viginity-computer-use-core
    xdg-output-unstable-v1
    ${WAYLAND_PROTOCOLS_DATADIR}/unstable/xdg-output/xdg-output-unstable-v1.xml)
computer_use_wayland_protocol(viginity-computer-use-core
    ext-foreign-toplevel-list-v1
    ${WAYLAND_PROTOCOLS_DATADIR}/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml)
computer_use_wayland_protocol(viginity-computer-use-core
    ext-image-capture-source-v1
    ${WAYLAND_PROTOCOLS_DATADIR}/staging/ext-image-capture-source/ext-image-capture-source-v1.xml)
computer_use_wayland_protocol(viginity-computer-use-core
    ext-image-copy-capture-v1
    ${WAYLAND_PROTOCOLS_DATADIR}/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml)

target_include_directories(viginity-computer-use-core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${PROTOCOL_DIR}
)

target_compile_definitions(viginity-computer-use-core PRIVATE
    VIGINITY_COMPUTER_USE_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(viginity-computer-use-core PUBLIC
    Viginity::ToolkitBase
    PkgConfig::WaylandClient
    PkgConfig::LibPng
    PkgConfig::LibJpeg
    PkgConfig::IcuUc
)

add_executable(viginity-computer-use src/main.cpp)
target_link_libraries(viginity-computer-use PRIVATE viginity-computer-use-core)

install(TARGETS viginity-computer-use
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    add_executable(viginity-computer-use-tests
        tests/computer_use_test.cpp
    )
    target_link_libraries(viginity-computer-use-tests PRIVATE
        viginity-computer-use-core
        GTest::gtest
        GTest::gtest_main
    )
    add_test(NAME viginity-computer-use-tests COMMAND viginity-computer-use-tests)
endif()
