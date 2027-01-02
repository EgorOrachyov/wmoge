wmoge_add_module(
    NAME serialization_tools DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/serialization_tools/block_file.hpp
        include/wmoge/serialization_tools/cooking.hpp
        include/wmoge/serialization_tools/diagnostics.hpp
        include/wmoge/serialization_tools/document.hpp
        include/wmoge/serialization_tools/node_id.hpp
        include/wmoge/serialization_tools/validation.hpp
    PRIVATE_SOURCES
        src/block_file.cpp
        src/cooking.cpp
        src/diagnostics.cpp
        src/document_reader.cpp
        src/document_writer.cpp
        src/scalar.cpp
        src/scalar_internal.hpp
        src/validation.cpp
    PUBLIC_DEPS core reflection
    PRIVATE_DEPS schema serialization
    PRIVATE_EXTERNAL_DEPS yaml
)

if(WG_BUILD_TESTS)
    set(serialization_fixtures schemas/fixture.wgschema)
    _wmoge_add_generation(serialization_tools_test wmoge_exe_schema_compiler "${CMAKE_CURRENT_SOURCE_DIR}/tests"
        serialization_tools_test generated ${serialization_fixtures})
    add_executable(wmoge_serialization_tools_tests
        tests/serialization_tools_test.cpp
        tests/generated/src/fixture.generated.cpp
        tests/generated/src/registration.generated.cpp)
    target_include_directories(wmoge_serialization_tools_tests PRIVATE tests/generated/include)
    target_link_libraries(wmoge_serialization_tools_tests PRIVATE
        wmoge::engine wmoge::reflection wmoge::serialization_tools wmoge::schema_tools wmoge_compiler
        wmoge::deps::yaml wmoge::deps::gtest_main)
    add_test(NAME wmoge_serialization_tools_tests COMMAND wmoge_serialization_tools_tests)
    add_test(NAME wmoge_serialization_tools_check COMMAND wmoge_exe_schema_compiler serialization_tools_test generated
        ${serialization_fixtures} --check
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(_multi)
        set_tests_properties(wmoge_serialization_tools_tests wmoge_serialization_tools_check
            PROPERTIES DISABLED "$<CONFIG:Shipping>")
    endif()
endif()
