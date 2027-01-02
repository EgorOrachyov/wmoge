wmoge_add_module(
    NAME input DOMAIN runtime LAYER 3
    PUBLIC_HEADERS
        include/wmoge/input/control.hpp
        include/wmoge/input/input_files.hpp
        include/wmoge/input/input_services.hpp
        include/wmoge/input/input_system.hpp
    PRIVATE_SOURCES
        src/control.cpp
        src/input_bindings.cpp
        src/input_files.cpp
        src/input_services.cpp
        src/input_system.cpp
        src/log.cpp
        src/log_internal.hpp
    PUBLIC_DEPS config core di math platform schema
    PRIVATE_DEPS io serialization
    SCHEMAS schemas/input_files.wgschema schemas/input_settings.wgschema
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_input_tests tests/input_test.cpp)
    target_include_directories(wmoge_input_tests PRIVATE ../io/tests)
    target_link_libraries(wmoge_input_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_input_tests COMMAND wmoge_input_tests)
endif()
