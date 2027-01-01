find_package(GTest)
if(NOT GTest_FOUND)
    message(FATAL_ERROR "BUILD_TESTING=ON needs GoogleTest (Debian: libgtest-dev)")
endif()
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)

add_library(viginity-test-loop STATIC loop_test_util.cpp)
target_link_libraries(viginity-test-loop PUBLIC viginity-core)

# viginity_add_test(name libraries...)
function(viginity_add_test name)
    add_executable(${name} ${name}.cpp gtest_toolkit_main.cpp)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE GTest::gtest viginity-core viginity-test-loop
        ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

viginity_add_test(main_loop_test viginity-toolkit-host)
viginity_add_test(core_test)
target_sources(core_test PRIVATE ${PROJECT_SOURCE_DIR}/src/core/compositor_options.cpp)
target_compile_definitions(core_test PRIVATE
    VIGINITY_PORTAL_BACKEND="${CMAKE_INSTALL_FULL_LIBEXECDIR}/xdg-desktop-portal-viginity"
    VIGINITY_SCREEN_RECORDER="${CMAKE_INSTALL_FULL_LIBEXECDIR}/viginity-screenrecorder"
    VIGINITY_BINDIR="${CMAKE_INSTALL_FULL_BINDIR}")

viginity_add_test(image_capture_test viginity-compositor-core viginity-session PkgConfig::WaylandClient)
viginity_add_test(serial_tracker_test viginity-wayland)
viginity_add_test(client_tracker_test viginity-wayland)
viginity_add_test(wayland_server_test viginity-wayland PkgConfig::WaylandClient)
viginity_add_test(scene_test viginity-scene)
viginity_add_test(shm_pool_test viginity-compositor-core)
viginity_add_test(buffer_test viginity-compositor-core)
viginity_add_test(surface_test viginity-compositor-core)
viginity_add_test(wayland_protocol_test viginity-compositor-core viginity-wayland-dmabuf
    PkgConfig::WaylandClient)
viginity_add_test(xkb_tracker_test viginity-input)
viginity_add_test(key_translator_test viginity-input)
viginity_add_test(keyboard_modifier_layout_test viginity-input)
viginity_add_test(input_test viginity-input)
viginity_add_test(vt_switch_test viginity-input)
viginity_add_test(computer_control_test viginity-computer-control)
viginity_add_test(remembered_apps_test viginity-computer-control)
viginity_add_test(touch_test viginity-input)
foreach(test pointer_acceleration_test touchpad_click_test)
    add_executable(${test} ${test}.cpp)
    target_link_libraries(${test} PRIVATE viginity-mouse-settings GTest::gtest_main)
    add_test(NAME ${test} COMMAND ${test})
endforeach()
add_executable(mouse_settings_test mouse_settings_test.cpp)
target_include_directories(mouse_settings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mouse_settings_test PRIVATE viginity-mouse-settings GTest::gtest_main)
add_test(NAME mouse_settings_test COMMAND mouse_settings_test)
add_executable(touchpad_settings_test touchpad_settings_test.cpp)
target_include_directories(touchpad_settings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(touchpad_settings_test PRIVATE viginity-mouse-settings GTest::gtest_main)
add_test(NAME touchpad_settings_test COMMAND touchpad_settings_test)
add_executable(touchscreen_settings_test touchscreen_settings_test.cpp)
target_include_directories(touchscreen_settings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(touchscreen_settings_test PRIVATE viginity-mouse-settings GTest::gtest_main)
add_test(NAME touchscreen_settings_test COMMAND touchscreen_settings_test)
add_executable(keyboard_settings_test keyboard_settings_test.cpp)
target_include_directories(keyboard_settings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(keyboard_settings_test PRIVATE viginity-keyboard-settings GTest::gtest_main)
add_test(NAME keyboard_settings_test COMMAND keyboard_settings_test)
viginity_add_test(drm_selection_test viginity-backend)
viginity_add_test(drm_properties_test viginity-backend)
viginity_add_test(drm_configuration_planner_test viginity-fake-drm)
viginity_add_test(legacy_modeset_test viginity-fake-drm)
viginity_add_test(drm_multi_device_planner_test viginity-backend)
viginity_add_test(drm_hotplug_monitor_test viginity-backend)
viginity_add_test(libseat_session_test viginity-backend)

add_executable(viginity-shm-demo manual/shm_client.cpp)
target_link_libraries(viginity-shm-demo PRIVATE PkgConfig::WaylandClient)

viginity_add_test(sub_surface_test viginity-compositor-core)
viginity_add_test(wm_test viginity-wm)
viginity_add_test(subsurface_output_protocol_test viginity-compositor-core PkgConfig::WaylandClient)
viginity_add_test(seat_protocol_test viginity-wayland-input viginity-wm
    PkgConfig::WaylandClient PkgConfig::Xkbcommon)
viginity_add_test(xdg_positioner_test viginity-wayland-shell)
viginity_add_test(shell_surface_test viginity-decoration)
viginity_add_test(shell_surface_crossfade_test viginity-decoration)
viginity_add_test(shell_surface_multi_display_test viginity-decoration)
viginity_add_test(shell_surface_popup_test viginity-decoration)
viginity_add_test(shell_surface_shadow_test viginity-decoration)
viginity_add_test(decoration_test viginity-decoration)
viginity_add_test(decoration_look_test viginity-decoration)
viginity_add_test(text_test viginity-decoration PkgConfig::TitleText)
viginity_add_test(xdg_shell_protocol_test viginity-wayland-shell viginity-wayland-input
    viginity-wayland-private-shell PkgConfig::WaylandClient)
viginity_add_test(status_item_protocol_test viginity-wayland-shell viginity-wayland-input
    PkgConfig::WaylandClient)
viginity_add_test(main_menu_protocol_test viginity-wayland-shell viginity-wayland-input
    PkgConfig::WaylandClient)
viginity_add_test(gtk_shell_protocol_test viginity-wayland-shell PkgConfig::WaylandClient)
viginity_add_test(protocol_binding_test viginity-wayland-globals PkgConfig::WaylandClient)
set_tests_properties(protocol_binding_test PROPERTIES TIMEOUT 60)
# VIGINITY_LIBFUZZER needs clang.
option(VIGINITY_LIBFUZZER "Build protocol_fuzzer for libFuzzer" OFF)
add_executable(protocol_fuzzer protocol_fuzzer.cpp)
target_include_directories(protocol_fuzzer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(protocol_fuzzer PRIVATE viginity-wayland-globals PkgConfig::WaylandClient)
if(VIGINITY_LIBFUZZER)
    target_compile_definitions(protocol_fuzzer PRIVATE VIGINITY_LIBFUZZER)
    target_compile_options(protocol_fuzzer PRIVATE -fsanitize=fuzzer,address)
    target_link_options(protocol_fuzzer PRIVATE -fsanitize=fuzzer,address)
else()
    add_test(NAME protocol_fuzzer COMMAND protocol_fuzzer)
    set_tests_properties(protocol_fuzzer PROPERTIES TIMEOUT 300)
endif()
viginity_add_test(xdg_foreign_protocol_test viginity-wayland-shell viginity-wayland-input
    PkgConfig::WaylandClient)
viginity_add_test(xdg_toplevel_drag_protocol_test viginity-wayland-shell viginity-wayland-input
    PkgConfig::WaylandClient)
viginity_add_test(foreign_toplevel_list_test viginity-wayland-private-shell viginity-input
    viginity-compositor-core PkgConfig::WaylandClient)
viginity_add_test(private_shell_protocol_test viginity-wayland-private-shell
    viginity-wayland-shell viginity-wayland-input PkgConfig::WaylandClient)
viginity_add_test(work_area_test viginity-wm)
viginity_add_test(dock_layout_test viginity-wm)
viginity_add_test(session_lock_test viginity-session viginity-wm viginity-scene viginity-decoration)
viginity_add_test(lock_wallpaper_test viginity-session viginity-scene)
viginity_add_test(accelerator_test viginity-accelerators viginity-session viginity-wm
    viginity-scene)
viginity_add_test(accelerator_dispatch_test viginity-accelerators viginity-session viginity-wm
    viginity-scene)
viginity_add_test(accelerator_switching_test viginity-accelerators viginity-session viginity-wm
    viginity-scene)
viginity_add_test(xdg_decoration_protocol_test viginity-wayland-shell viginity-wayland-input
    viginity-decoration PkgConfig::WaylandClient)
add_executable(viginity-subsurface-demo manual/subsurface_client.cpp)
target_link_libraries(viginity-subsurface-demo PRIVATE PkgConfig::WaylandClient)

add_executable(viginity-xdg-demo manual/xdg_client.cpp)
target_link_libraries(viginity-xdg-demo PRIVATE PkgConfig::WaylandClient viginity-protocols)

add_executable(viginity-decoration-demo manual/decoration_client.cpp)
target_link_libraries(viginity-decoration-demo
    PRIVATE PkgConfig::WaylandClient viginity-protocols)

add_executable(viginity-shell-session-launcher manual/shell_session_launcher.cpp)

add_executable(viginity-input-demo manual/input_client.cpp)
target_link_libraries(viginity-input-demo PRIVATE PkgConfig::WaylandClient PkgConfig::Xkbcommon)
target_compile_definitions(subsurface_output_protocol_test PRIVATE
    SUBSURFACE_DEMO_PATH="$<TARGET_FILE:viginity-subsurface-demo>")
add_dependencies(subsurface_output_protocol_test viginity-subsurface-demo)

viginity_add_test(output_scheduler_test viginity-output-scheduler viginity-compositor-core viginity-decoration)

viginity_add_test(clipboard_protocol_test viginity-wayland-input PkgConfig::WaylandClient)
set_tests_properties(clipboard_protocol_test PROPERTIES TIMEOUT 30)

viginity_add_test(selection_test viginity-input)

viginity_add_test(dmabuf_test viginity-wayland-dmabuf viginity-compositor-core
    PkgConfig::WaylandClient PkgConfig::Libdrm)

viginity_add_test(shadow_test viginity-decoration)
viginity_add_test(shadow_controller_test viginity-decoration)
viginity_add_test(shadow_pixel_test viginity-decoration viginity-render)
set_tests_properties(shadow_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")

viginity_add_test(motion_test viginity-scene)
viginity_add_test(window_animation_test viginity-scene)
viginity_add_test(genie_test viginity-scene)
viginity_add_test(effect_preferences_test viginity-wm)
viginity_add_test(screen_transition_node_test viginity-scene)
viginity_add_test(desk_switch_node_test viginity-scene)
viginity_add_test(desks_test viginity-wm)
viginity_add_test(overview_layout_test viginity-wm)
viginity_add_test(overview_node_test viginity-scene)
viginity_add_test(overview_test viginity-wm)
viginity_add_test(show_desktop_test viginity-wm)
viginity_add_test(hot_corner_test viginity-accelerators)
viginity_add_test(menu_shortcut_test viginity-accelerators)

viginity_add_test(cursor_test viginity-cursor)
viginity_add_test(output_cursor_router_test viginity-cursor)

viginity_add_test(overlay_candidate_test viginity-scene)
viginity_add_test(plane_assignment_test viginity-backend PkgConfig::Libdrm)
viginity_add_test(sync_fence_test viginity-sync viginity-compositor-core)
viginity_add_test(commit_readiness_test viginity-sync viginity-compositor-core)

add_library(viginity-fake-drm STATIC fake_drm_device.cpp fake_drm_device.h)
target_include_directories(viginity-fake-drm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(viginity-fake-drm PUBLIC viginity-backend PkgConfig::Libdrm)

viginity_add_test(scanout_test viginity-fake-drm viginity-compositor-core)
viginity_add_test(hardware_cursor_test viginity-fake-drm viginity-cursor viginity-session)

viginity_add_test(window_hints_protocol_test viginity-wayland-shell PkgConfig::WaylandClient)
viginity_add_test(surface_blur_protocol_test viginity-wayland-shell PkgConfig::WaylandClient)
viginity_add_test(ext_background_effect_protocol_test viginity-wayland-shell PkgConfig::WaylandClient)

viginity_add_test(dnd_protocol_test viginity-cursor viginity-wayland-input
    viginity-wayland-private-shell PkgConfig::WaylandClient)

viginity_add_test(data_control_protocol_test viginity-wayland-input viginity-wayland-private-shell
    viginity-wayland-shell PkgConfig::WaylandClient)

viginity_add_test(dnd_toolkit_test viginity-wayland-input viginity-wayland-shell PkgConfig::WaylandClient)
target_compile_definitions(dnd_toolkit_test PRIVATE GTK_DND_CLIENT="${CMAKE_CURRENT_SOURCE_DIR}/dnd/gtk_client.py")
set_tests_properties(dnd_toolkit_test PROPERTIES TIMEOUT 70)

set_tests_properties(private_shell_protocol_test PROPERTIES TIMEOUT 60)

viginity_add_test(viewporter_test viginity-compositor-core)
viginity_add_test(viewporter_protocol_test viginity-compositor-core PkgConfig::WaylandClient)
set_tests_properties(viewporter_protocol_test PROPERTIES TIMEOUT 30)
viginity_add_test(viewporter_pixel_test viginity-compositor-core viginity-input viginity-render
    PkgConfig::Gbm PkgConfig::Libdrm)
set_tests_properties(viewporter_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")

viginity_add_test(fractional_scale_protocol_test viginity-compositor-core PkgConfig::WaylandClient)
set_tests_properties(fractional_scale_protocol_test PROPERTIES TIMEOUT 30)

viginity_add_test(fractional_scale_pixel_test viginity-compositor-core viginity-render)
set_tests_properties(fractional_scale_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")

viginity_add_test(output_scale_test viginity-input)
viginity_add_test(display_types_test viginity-display)
viginity_add_test(edid_test viginity-display)
viginity_add_test(display_preferences_test viginity-display)
viginity_add_test(look_test viginity-core)
viginity_add_test(recommended_scale_test viginity-display)
viginity_add_test(display_transform_test viginity-display)
viginity_add_test(mirror_transform_test viginity-display)
viginity_add_test(display_layout_test viginity-display)
viginity_add_test(chromeos_display_layout_test viginity-display)
viginity_add_test(display_configuration_validator_test viginity-display)
viginity_add_test(display_manager_test viginity-display)
viginity_add_test(native_display_delegate_test viginity-display)
target_sources(native_display_delegate_test PRIVATE
    fake_native_display_delegate.cpp fake_native_display_delegate.h)
viginity_add_test(display_configuration_controller_test viginity-display)
target_sources(display_configuration_controller_test PRIVATE
    fake_native_display_delegate.cpp fake_native_display_delegate.h)
viginity_add_test(night_light_test viginity-display)
viginity_add_test(display_config_service_test viginity-display-ipc)
target_sources(display_config_service_test PRIVATE
    fake_native_display_delegate.cpp fake_native_display_delegate.h)

viginity_add_test(presentation_test viginity-compositor-core)
viginity_add_test(presentation_protocol_test viginity-compositor-core PkgConfig::WaylandClient)
add_executable(viginity-presentation-client manual/presentation_client.cpp)
target_link_libraries(viginity-presentation-client PRIVATE viginity-protocols PkgConfig::WaylandClient)

viginity_add_test(drm_output_test viginity-backend viginity-compositor-core PkgConfig::WaylandClient)
target_sources(drm_output_test PRIVATE fake_drm_device.cpp)
set_tests_properties(drm_output_test PROPERTIES TIMEOUT 60 ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")

viginity_add_test(window_visual_test viginity-decoration)
viginity_add_test(window_visual_pixel_test viginity-decoration viginity-render)
set_tests_properties(window_visual_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
add_executable(toolkit-resize-client visuals/toolkit_client.cpp)
target_link_libraries(toolkit-resize-client PRIVATE Viginity::Toolkit)
# The GTK clients activate portal and gvfs services on the session bus.
viginity_add_test(window_visual_toolkit_test viginity-wayland-input viginity-wayland-shell
    viginity-decoration viginity-render PkgConfig::WaylandClient)
target_compile_definitions(window_visual_toolkit_test PRIVATE
    TOOLKIT_RESIZE_CLIENT="$<TARGET_FILE:toolkit-resize-client>"
    ELECTRON_VISUAL_CLIENT="${CMAKE_CURRENT_SOURCE_DIR}/visuals/electron_client.js")
add_dependencies(window_visual_toolkit_test toolkit-resize-client)
# Its GTK and Electron clients render in software too, and miss their resize
# deadlines while the other pixel tests share the CPU.
set_tests_properties(window_visual_toolkit_test PROPERTIES TIMEOUT 70 RUN_SERIAL TRUE
    ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")

if(VIGINITY_ENABLE_XWAYLAND)
    viginity_add_test(xwayland_runtime_test viginity-xwayland)
    viginity_add_test(window_icon_test viginity-xwayland)
    viginity_add_test(xwayland_test viginity-xwayland viginity-wayland-shell viginity-wayland-input viginity-render viginity-decoration PkgConfig::WaylandClient)
    add_executable(xwayland-startup-fault manual/xwayland_startup_fault.cpp)
    target_compile_definitions(xwayland_test PRIVATE XWAYLAND_FAULT_PATH="$<TARGET_FILE:xwayland-startup-fault>")
    add_executable(x11-test-client xwayland/x11_client.cpp)
    target_link_libraries(x11-test-client PRIVATE PkgConfig::Xcb)
    target_compile_definitions(xwayland_test PRIVATE X11_TEST_CLIENT="$<TARGET_FILE:x11-test-client>"
        GTK_DND_CLIENT="${CMAKE_CURRENT_SOURCE_DIR}/dnd/gtk_client.py")
    add_dependencies(xwayland_test xwayland-startup-fault x11-test-client)
    set_tests_properties(xwayland_test PROPERTIES TIMEOUT 90 ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
endif()

viginity_add_test(display_runtime_test viginity-display-runtime viginity-session)

viginity_add_test(capture_pixel_test viginity-render)
viginity_add_test(render_internals_test viginity-render PkgConfig::Gbm PkgConfig::Libdrm)
set_tests_properties(render_internals_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(texture_grid_test viginity-render)
set_tests_properties(texture_grid_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
set_tests_properties(capture_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(desk_switch_pixel_test viginity-scene viginity-render)
set_tests_properties(desk_switch_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(overview_pixel_test viginity-scene viginity-render)
set_tests_properties(overview_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(wallpaper_pixel_test viginity-scene viginity-render)
set_tests_properties(wallpaper_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
set_tests_properties(image_capture_test PROPERTIES TIMEOUT 15)


viginity_add_test(damage_test viginity-compositor-core)
viginity_add_test(damage_pixel_test viginity-scene viginity-render)
set_tests_properties(damage_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(kept_blur_pixel_test viginity-scene viginity-render)
set_tests_properties(kept_blur_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(damage_gbm_test viginity-scene viginity-render PkgConfig::Gbm)
viginity_add_test(dmabuf_format_gbm_test viginity-render PkgConfig::Gbm)
viginity_add_test(capture_dmabuf_gbm_test viginity-render PkgConfig::Gbm PkgConfig::Libdrm)

viginity_add_test(idle_notify_protocol_test viginity-wayland-input PkgConfig::WaylandClient)

viginity_add_test(auth_controller_test viginity-auth)
viginity_add_test(switcher_view_test viginity-switcher)
viginity_add_test(shell_test viginity-shell viginity-computer-control viginity-session
    viginity-wayland-input)
target_sources(shell_test PRIVATE ${PROJECT_SOURCE_DIR}/src/core/computer_control_environment.cpp)
viginity_add_test(shell_gpu_pixel_test viginity-shell viginity-render)
set_tests_properties(shell_gpu_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
add_executable(viginity-shell-memory-bench manual/shell_memory_bench.cpp)
target_include_directories(viginity-shell-memory-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(viginity-shell-memory-bench PRIVATE viginity-shell-osd viginity-shell-dock-view
    viginity-shell-wallpaper viginity-shell-launchpad-view viginity-shell-notification-view viginity-shell-notification
    viginity-shell-screenshot
    viginity-decoration viginity-render viginity-test-loop)
viginity_add_test(panel_gpu_pixel_test viginity-auth viginity-render)
target_include_directories(panel_gpu_pixel_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_tests_properties(panel_gpu_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(switcher_gpu_pixel_test viginity-switcher viginity-render)
set_tests_properties(switcher_gpu_pixel_test PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
viginity_add_test(auth_ui_test viginity-auth)
target_compile_definitions(auth_ui_test PRIVATE VIGINITY_PO_DIR="${PROJECT_SOURCE_DIR}/po")
viginity_add_test(greetd_backend_test viginity-auth)
viginity_add_test(screen_saver_service_test viginity-session)
viginity_add_test(applications_service_test viginity-session)
viginity_add_test(desks_service_test viginity-session)

viginity_add_test(window_debug_service_test viginity-session)

viginity_add_test(sleep_lock_test viginity-session)

viginity_add_test(power_button_test viginity-session)

viginity_add_test(input_method_protocol_test viginity-wayland-input PkgConfig::WaylandClient)
set_tests_properties(input_method_protocol_test PROPERTIES TIMEOUT 45)

add_executable(input_method_settings_test input_method_settings_test.cpp)
target_include_directories(input_method_settings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(input_method_settings_test PRIVATE viginity-input-method-settings
    GTest::gtest_main)
add_test(NAME input_method_settings_test COMMAND input_method_settings_test)

add_executable(input_method_launched_client input_method/launched_client.cpp)
target_link_libraries(input_method_launched_client PRIVATE PkgConfig::WaylandClient)
viginity_add_test(input_method_launcher_test viginity-wayland-input
    viginity-wayland-private-shell PkgConfig::WaylandClient)
target_compile_definitions(input_method_launcher_test PRIVATE
    VIGINITY_LAUNCHED_CLIENT="$<TARGET_FILE:input_method_launched_client>")
add_dependencies(input_method_launcher_test input_method_launched_client)
set_tests_properties(input_method_launcher_test PROPERTIES TIMEOUT 60)

# Sanitizer builds need a scale of about 5.
set(VIGINITY_TEST_TIMEOUT_SCALE 1 CACHE STRING "Multiplier for every test's TIMEOUT")
if(NOT VIGINITY_TEST_TIMEOUT_SCALE EQUAL 1)
    get_directory_property(viginity_all_tests TESTS)
    foreach(test ${viginity_all_tests})
        get_test_property(${test} TIMEOUT timeout)
        if(timeout AND NOT timeout STREQUAL "NOTFOUND")
            math(EXPR scaled "${timeout} * ${VIGINITY_TEST_TIMEOUT_SCALE}")
            set_tests_properties(${test} PROPERTIES TIMEOUT ${scaled})
        endif()
    endforeach()
endif()

add_subdirectory(shell)

# viginity-swapd is a standalone system service, so its tests use the plain
# GoogleTest main rather than the compositor's main loop.
add_executable(swapd_policy_test swapd_policy_test.cpp)
target_link_libraries(swapd_policy_test PRIVATE viginity-swapd-core GTest::gtest_main)
add_test(NAME swapd_policy_test COMMAND swapd_policy_test)
# The last test fails when a test left a process behind or ran outside the
# launcher; ctest runs it after every other test, also when only some are
# chosen.
add_test(NAME isolation-start COMMAND ${VIGINITY_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/isolate.py
    --start ${VIGINITY_TEST_RECORD})
add_test(NAME isolation-check
    COMMAND ${VIGINITY_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/isolate.py --check ${VIGINITY_TEST_RECORD}/writes.log
        --since ${VIGINITY_TEST_RECORD}/since --ctest ${CMAKE_CTEST_COMMAND} ${CMAKE_BINARY_DIR})
set_tests_properties(isolation-start PROPERTIES FIXTURES_SETUP isolation)
set_tests_properties(isolation-check PROPERTIES FIXTURES_CLEANUP isolation)
foreach(directory ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/shell)
    get_property(tests DIRECTORY ${directory} PROPERTY TESTS)
    list(REMOVE_ITEM tests isolation-start isolation-check)
    set_property(TEST ${tests} DIRECTORY ${directory} APPEND PROPERTY FIXTURES_REQUIRED isolation)
endforeach()
