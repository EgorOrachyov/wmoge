# rapidyaml reports errors only through exceptions, so its adapter is compiled with them and catches all of them.
add_library(wmoge_shader_tools_yaml STATIC src/yaml.cpp src/yaml_internal.hpp)
add_library(wmoge::deps::shader_tools_yaml ALIAS wmoge_shader_tools_yaml)
target_compile_features(wmoge_shader_tools_yaml PRIVATE cxx_std_20)
target_include_directories(wmoge_shader_tools_yaml PRIVATE ../../runtime/core/include)
target_link_libraries(wmoge_shader_tools_yaml PRIVATE wmoge::deps::rapidyaml)
if(MSVC)
    target_compile_options(wmoge_shader_tools_yaml PRIVATE /W4 /utf-8 ${_wmoge_vendor_exception_flag})
else()
    target_compile_options(wmoge_shader_tools_yaml PRIVATE -Wall -Wextra)
endif()

wmoge_add_module(
    NAME shader_tools DOMAIN dev
    PUBLIC_HEADERS include/wmoge/shader_tools/compiler.hpp
    PRIVATE_SOURCES
        src/casing_internal.hpp
        src/compiler.cpp
        src/declaration.cpp
        src/declaration_internal.hpp
        src/dxc.cpp
        src/dxc_internal.hpp
        src/files.cpp
        src/files_internal.hpp
        src/generator.cpp
        src/generator_internal.hpp
        src/library_writer.cpp
        src/library_writer_internal.hpp
        src/render_state.cpp
        src/spirv.cpp
        src/spirv_internal.hpp
    PUBLIC_DEPS core
    PRIVATE_DEPS platform rhi shader
    PRIVATE_EXTERNAL_DEPS dxc shader_tools_yaml
)

if(WG_BUILD_TESTS)
    set(shader_fixtures shaders/sample.yaml shaders/sample_types.yaml)
    _wmoge_add_generation(shaders_shader_tools_test wmoge_exe_shader_compiler "${CMAKE_CURRENT_SOURCE_DIR}/tests"
        generate shader_tools_test generated ${shader_fixtures})
    add_executable(wmoge_shader_tools_tests tests/shader_tools_test.cpp)
    target_include_directories(wmoge_shader_tools_tests PRIVATE tests/generated/include)
    target_compile_definitions(wmoge_shader_tools_tests PRIVATE
        "WG_SHADER_FIXTURES=\"${CMAKE_CURRENT_SOURCE_DIR}/tests\"")
    target_link_libraries(wmoge_shader_tools_tests PRIVATE
        wmoge::engine wmoge::shader_tools wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_shader_tools_tests COMMAND wmoge_shader_tools_tests)
    add_test(NAME wmoge_shader_tools_check COMMAND wmoge_exe_shader_compiler generate shader_tools_test generated
        ${shader_fixtures} --check
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(_multi)
        set_tests_properties(wmoge_shader_tools_tests wmoge_shader_tools_check
            PROPERTIES DISABLED "$<CONFIG:Shipping>")
    endif()
endif()
