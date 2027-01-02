wmoge_add_module(
    NAME save DOMAIN runtime LAYER 2
    PUBLIC_HEADERS
        include/wmoge/save/save_buffer.hpp
        include/wmoge/save/save_reader.hpp
        include/wmoge/save/save_section.hpp
        include/wmoge/save/save_services.hpp
        include/wmoge/save/save_snapshot.hpp
        include/wmoge/save/save_system.hpp
        include/wmoge/save/save_writer.hpp
    PRIVATE_SOURCES
        src/log.cpp
        src/log_internal.hpp
        src/save_buffer.cpp
        src/save_file.cpp
        src/save_file_internal.hpp
        src/save_reader.cpp
        src/save_services.cpp
        src/save_snapshot.cpp
        src/save_system.cpp
        src/save_values_internal.hpp
        src/save_writer.cpp
    PUBLIC_DEPS core di io jobs schema serialization
    PRIVATE_DEPS compression config
    SCHEMAS schemas/save_settings.wgschema
)

if(WG_BUILD_TESTS)
    set(save_fixtures schemas/new_game.wgschema schemas/old_game.wgschema)
    if(TARGET wmoge_exe_schema_compiler)
        _wmoge_add_generation(save_test wmoge_exe_schema_compiler "${CMAKE_CURRENT_SOURCE_DIR}/tests"
            save_test generated ${save_fixtures})
    endif()
    add_executable(wmoge_save_tests
        tests/save_system_test.cpp
        tests/save_values_test.cpp
        tests/generated/src/new_game.generated.cpp
        tests/generated/src/old_game.generated.cpp)
    target_include_directories(wmoge_save_tests PRIVATE tests/generated/include ../io/tests)
    target_link_libraries(wmoge_save_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_save_tests COMMAND wmoge_save_tests)
    if(TARGET wmoge_exe_schema_compiler)
        add_test(NAME wmoge_save_check COMMAND wmoge_exe_schema_compiler save_test generated ${save_fixtures}
            --check
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        if(_multi)
            set_tests_properties(wmoge_save_check PROPERTIES DISABLED "$<CONFIG:Shipping>")
        endif()
    endif()
endif()
