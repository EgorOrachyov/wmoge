wmoge_add_module(
    NAME project DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/project/input_loader.hpp
        include/wmoge/project/plugin_file.hpp
        include/wmoge/project/project_file.hpp
        include/wmoge/project/project_loader.hpp
        include/wmoge/project/runtime_loader.hpp
    PRIVATE_SOURCES
        generated/src/input_binding.generated.cpp
        generated/src/plugin_file.generated.cpp
        generated/src/registration.generated.cpp
        src/file_utils.cpp
        src/file_utils_internal.hpp
        src/input_loader.cpp
        src/log.cpp
        src/log_internal.hpp
        src/plugin_file.cpp
        src/project_file.cpp
        src/project_loader.cpp
        src/runtime_loader.cpp
    PUBLIC_DEPS app core input plugin runtime schema schema_tools serialization_tools
    PRIVATE_DEPS ecs io jobs reflection serialization
    PRIVATE_EXTERNAL_DEPS yaml
    SCHEMAS schemas/plugin_file.wgschema schemas/input_binding.wgschema
)
target_include_directories(wmoge_module_project PUBLIC generated/include)

if(WG_BUILD_TESTS)
    add_executable(wmoge_project_tests tests/project_test.cpp)
    target_link_libraries(wmoge_project_tests PRIVATE
        wmoge::engine wmoge::project wmoge::serialization_tools wmoge::reflection wmoge::schema_tools
        wmoge_compiler wmoge::deps::gtest_main)
    add_dependencies(wmoge_project_tests wmoge_runtime_files)
    add_test(NAME wmoge_project_tests COMMAND wmoge_project_tests)
    if(_multi)
        set_tests_properties(wmoge_project_tests PROPERTIES DISABLED "$<CONFIG:Shipping>")
    endif()
endif()
