set(schema_fixtures schemas/sample.wgschema schemas/types.wgschema)
install(FILES include/wmoge/schema_tools/description.hpp DESTINATION include/wmoge/schema_tools
    CONFIGURATIONS Debug Development)
if(WG_HOST_TOOLS_DIR)
    wmoge_schema_inputs(schema_tools "${CMAKE_CURRENT_SOURCE_DIR}" ${schema_fixtures})
    return()
endif()

wmoge_add_module(
    NAME schema_tools DOMAIN dev
    PUBLIC_HEADERS include/wmoge/schema_tools/compiler.hpp include/wmoge/schema_tools/description.hpp
    PRIVATE_SOURCES src/compiler.cpp src/parser_internal.hpp src/resolver_internal.hpp src/generator_internal.hpp
    PUBLIC_DEPS core
    SCHEMAS ${schema_fixtures}
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_schema_tests tests/schema_test.cpp
        generated/src/sample.generated.cpp
        generated/src/types.generated.cpp
        generated/src/registration.generated.cpp)
    target_include_directories(wmoge_schema_tests PRIVATE generated/include)
    target_link_libraries(wmoge_schema_tests PRIVATE wmoge::engine wmoge::schema_tools wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_schema_tests COMMAND wmoge_schema_tests)
    add_test(NAME wmoge_schema_check COMMAND wmoge_exe_schema_compiler schema_tools generated
        ${schema_fixtures} --check
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    if(_multi)
        set_tests_properties(wmoge_schema_tests wmoge_schema_check PROPERTIES DISABLED "$<CONFIG:Shipping>")
    endif()
endif()
