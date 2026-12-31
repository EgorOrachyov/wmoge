if(WIN32)
    set(platform_native_sources
        src/glfw/native_window_windows.cpp
        src/windows/clock_windows.cpp
        src/windows/command_line_windows.cpp
        src/windows/crash_handler_windows.cpp
        src/windows/dynamic_library_windows.cpp
        src/windows/native_windows.cpp
        src/windows/native_windows_internal.hpp
        src/windows/system_info_windows.cpp
        src/windows/system_paths_windows.cpp
        src/windows/thread_windows.cpp)
else()
    set(platform_native_sources
        src/posix/clock_posix.cpp
        src/posix/command_line_posix.cpp
        src/posix/crash_handler_posix.cpp
        src/posix/dynamic_library_posix.cpp
        src/posix/native_posix_internal.hpp
        src/posix/system_paths_posix.cpp
        src/posix/system_paths_posix_internal.hpp
        src/posix/thread_posix.cpp)
    if(APPLE)
        list(APPEND platform_native_sources
            src/glfw/native_window_macos.cpp
            src/macos/fault_context_macos.cpp
            src/macos/system_info_macos.cpp
            src/macos/system_paths_macos.cpp
            src/macos/thread_macos.cpp)
    else()
        list(APPEND platform_native_sources
            src/glfw/native_window_linux.cpp
            src/linux/fault_context_linux.cpp
            src/linux/system_info_linux.cpp
            src/linux/system_paths_linux.cpp
            src/linux/thread_linux.cpp)
    endif()
endif()

wmoge_add_module(
    NAME platform DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/platform/clock.hpp
        include/wmoge/platform/command_line.hpp
        include/wmoge/platform/crash_handler.hpp
        include/wmoge/platform/dynamic_library.hpp
        include/wmoge/platform/event.hpp
        include/wmoge/platform/platform_services.hpp
        include/wmoge/platform/system_info.hpp
        include/wmoge/platform/system_paths.hpp
        include/wmoge/platform/thread.hpp
        include/wmoge/platform/unicode.hpp
        include/wmoge/platform/window.hpp
        include/wmoge/platform/window_system.hpp
    PRIVATE_SOURCES
        src/crash_handler.cpp
        src/crash_handler_internal.hpp
        src/event.cpp
        src/event_queue.cpp
        src/event_queue_internal.hpp
        src/gamepad_internal.hpp
        src/glfw/glfw_internal.hpp
        src/glfw/glfw_keys.cpp
        src/glfw/glfw_window_system.cpp
        src/glfw/glfw_window_system_internal.hpp
        src/log.cpp
        src/log_internal.hpp
        src/platform_services.cpp
        src/thread.cpp
        src/thread_internal.hpp
        src/unicode.cpp
        ${platform_native_sources}
    PUBLIC_DEPS core di
    PRIVATE_EXTERNAL_DEPS glfw magic_enum
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_platform_tests
        tests/event_queue_test.cpp
        tests/process_test.cpp
        tests/thread_test.cpp
        tests/unicode_test.cpp
        # The queue is internal and not exported from the shared engine.
        src/event_queue.cpp)
    target_include_directories(wmoge_platform_tests PRIVATE src)
    target_link_libraries(wmoge_platform_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_platform_tests COMMAND wmoge_platform_tests)
endif()
