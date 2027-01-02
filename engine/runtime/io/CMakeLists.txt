if(WIN32)
    set(io_native_sources src/windows/native_file_windows.cpp)
else()
    set(io_native_sources src/posix/native_file_posix.cpp)
endif()

wmoge_add_module(
    NAME io DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/io/async_io.hpp
        include/wmoge/io/completion.hpp
        include/wmoge/io/file_system.hpp
        include/wmoge/io/file_writer.hpp
        include/wmoge/io/io_services.hpp
        include/wmoge/io/path.hpp
    PRIVATE_SOURCES
        src/async_io.cpp
        src/completion.cpp
        src/file_system.cpp
        src/file_table.cpp
        src/file_table_internal.hpp
        src/file_writer.cpp
        src/io_scheduler.cpp
        src/io_scheduler_internal.hpp
        src/io_services.cpp
        src/log.cpp
        src/log_internal.hpp
        src/native_file_internal.hpp
        src/path.cpp
        ${io_native_sources}
    PUBLIC_DEPS core di platform
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_io_tests
        tests/async_io_test.cpp
        tests/file_system_test.cpp
        tests/path_test.cpp)
    target_link_libraries(wmoge_io_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_io_tests COMMAND wmoge_io_tests)
endif()
