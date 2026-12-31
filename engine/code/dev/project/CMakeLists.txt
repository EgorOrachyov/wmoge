wmoge_add_module(
    NAME project DOMAIN dev
    PUBLIC_HEADERS include/wmoge/project/plugin_file.hpp
    PRIVATE_SOURCES
        generated/src/plugin_file.generated.cpp
        generated/src/registration.generated.cpp
        src/plugin_file.cpp
    PUBLIC_DEPS core schema schema_tools serialization_tools
    PRIVATE_DEPS reflection
    SCHEMAS schemas/plugin_file.wgschema
)
target_include_directories(wmoge_module_project PUBLIC generated/include)

if(WG_BUILD_TESTS)
    add_executable(wmoge_project_tests tests/project_test.cpp)
    target_link_libraries(wmoge_project_tests PRIVATE
        wmoge::engine wmoge::project wmoge::serialization_tools wmoge::reflection wmoge::schema_tools
        wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_project_tests COMMAND wmoge_project_tests)
    if(_multi)
        set_tests_properties(wmoge_project_tests PROPERTIES DISABLED "$<CONFIG:Shipping>")
    endif()
endif()
