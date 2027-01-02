wmoge_add_module(
    NAME config DOMAIN runtime LAYER 2
    PUBLIC_HEADERS
        include/wmoge/config/config_services.hpp
        include/wmoge/config/line_reader.hpp
        include/wmoge/config/player_file.hpp
        include/wmoge/config/settings.hpp
        include/wmoge/config/settings_store.hpp
    PRIVATE_SOURCES
        src/config_services.cpp
        src/log.cpp
        src/log_internal.hpp
        src/line_reader.cpp
        src/player_file.cpp
        src/setting_value.cpp
        src/setting_value_internal.hpp
        src/settings.cpp
        src/settings_store.cpp
    PUBLIC_DEPS core di io schema
    PRIVATE_DEPS platform
)

if(WG_BUILD_TESTS)
    set(config_fixtures schemas/options.wgschema)
    if(TARGET wmoge_exe_schema_compiler)
        _wmoge_add_generation(config_test wmoge_exe_schema_compiler "${CMAKE_CURRENT_SOURCE_DIR}/tests"
            config_test generated ${config_fixtures})
    endif()
    add_executable(wmoge_config_tests
        tests/settings_store_test.cpp
        tests/settings_test.cpp
        tests/generated/src/options.generated.cpp
        tests/generated/src/registration.generated.cpp)
    target_include_directories(wmoge_config_tests PRIVATE tests/generated/include ../io/tests)
    target_link_libraries(wmoge_config_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_config_tests COMMAND wmoge_config_tests)
    if(TARGET wmoge_exe_schema_compiler)
        add_test(NAME wmoge_config_check COMMAND wmoge_exe_schema_compiler config_test generated ${config_fixtures}
            --check
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        if(_multi)
            set_tests_properties(wmoge_config_check PROPERTIES DISABLED "$<CONFIG:Shipping>")
        endif()
    endif()
endif()
