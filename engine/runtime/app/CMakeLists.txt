wmoge_add_module(
    NAME app DOMAIN runtime LAYER 4
    PUBLIC_HEADERS
        include/wmoge/app/app_services.hpp
        include/wmoge/app/application.hpp
        include/wmoge/app/application_context.hpp
        include/wmoge/app/frame_clock.hpp
        include/wmoge/app/project.hpp
    PRIVATE_SOURCES
        src/application.cpp
        src/frame_clock.cpp
        src/log.cpp
        src/log_internal.hpp
        src/log_output.cpp
        src/log_output_internal.hpp
        src/project.cpp
    PUBLIC_DEPS core di platform plugin schema
    PRIVATE_DEPS config io serialization
    SCHEMAS schemas/app_settings.wgschema schemas/project_desc.wgschema
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_app_tests tests/app_test.cpp)
    target_link_libraries(wmoge_app_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_app_tests COMMAND wmoge_app_tests)
    # A relative folder is resolved against the working directory.
    add_test(NAME wmoge_app_command_line COMMAND wmoge_app_tests --gtest_filter=AppTest.ReadsTheCommandLine
        --project tests --set app.frame_limit=30
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(wmoge_app_command_line PROPERTIES FAIL_REGULAR_EXPRESSION "SKIPPED")
endif()
