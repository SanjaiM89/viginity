project(viginity-vdagentd)
set(TARGET viginity-vdagentd)

find_package(PkgConfig REQUIRED)
pkg_check_modules(VdAgentdSystemd REQUIRED IMPORTED_TARGET libsystemd)
pkg_check_modules(VdAgentdUdev REQUIRED IMPORTED_TARGET libudev)

# What the daemon decides, without I/O; the tests build it too.
add_library(viginity-vdagentd-logic STATIC pointer.cpp pointer.h relay.cpp relay.h)
set_target_properties(viginity-vdagentd-logic PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_include_directories(viginity-vdagentd-logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(viginity-vdagentd-logic PUBLIC viginity-vdagent-logic)

add_executable(${TARGET}
    main.cpp
    agentserver.cpp
    agentserver.h
    daemon.cpp
    daemon.h
    displaysize.cpp
    displaysize.h
    sessionaccess.cpp
    sessionaccess.h
    uinputpointer.cpp
    uinputpointer.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../viginity-services/vdagent/vdagentchannel.cpp
)
set_target_properties(${TARGET} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_include_directories(${TARGET} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../viginity-services/vdagent)
target_link_libraries(${TARGET} PRIVATE
    viginity-vdagentd-logic
    Viginity::ToolkitBase
    PkgConfig::VdAgentdSystemd
    PkgConfig::VdAgentdUdev
)

configure_file(viginity-vdagentd.service.in viginity-vdagentd.service @ONLY)

install(TARGETS ${TARGET} DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/viginity-vdagentd.service DESTINATION lib/systemd/system)
