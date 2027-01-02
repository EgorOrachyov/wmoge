wmoge_add_plugin(
    NAME light_baking DOMAIN dev
    MODULES light_baking
    PUBLIC_HEADERS
        code/dev/light_baking/include/wmoge/light_baking/gpu_light_baker.hpp
    PRIVATE_SOURCES
        code/dev/light_baking/src/bvh.cpp
        code/dev/light_baking/src/bvh_internal.hpp
        code/dev/light_baking/src/cubemap.cpp
        code/dev/light_baking/src/cubemap_internal.hpp
        code/dev/light_baking/src/gpu_commands.cpp
        code/dev/light_baking/src/gpu_commands_internal.hpp
        code/dev/light_baking/src/gpu_light_baker.cpp
        code/dev/light_baking/src/light_baking_plugin.cpp
        code/dev/light_baking/src/material_images.cpp
        code/dev/light_baking/src/material_images_internal.hpp
        code/dev/light_baking/src/probe_results.cpp
        code/dev/light_baking/src/probe_results_internal.hpp
        code/dev/light_baking/src/scene_geometry.cpp
        code/dev/light_baking/src/scene_geometry_internal.hpp
        code/dev/light_baking/src/scene_tracer.cpp
        code/dev/light_baking/src/scene_tracer_internal.hpp
    MODULE_DEPS cooking core math plugin rdg reflection render rhi scene_tools schema shader texture_tools
)
target_include_directories(wmoge_plugin_light_baking PRIVATE
    generated/include "${wmoge_SOURCE_DIR}/engine/generated/include")
foreach(_module scene_tools texture_tools cooking asset_tools ddc serialization_tools reflection schema_tools)
    target_link_libraries(wmoge_plugin_light_baking PUBLIC wmoge::${_module})
endforeach()

wmoge_add_shaders(light_baking DIRECTORY . DECLARATIONS
    shaders/probes_cs.yaml
    shaders/reflection_cs.yaml
    shaders/trace.yaml)
_wmoge_exclude_from_shipping(wmoge_plugin_light_baking)

if(WG_BUILD_TESTS)
    add_executable(wmoge_light_baking_tests
        code/dev/light_baking/src/bvh.cpp
        code/dev/light_baking/src/cubemap.cpp
        code/dev/light_baking/src/probe_results.cpp
        code/dev/light_baking/tests/baking_test.cpp
        code/dev/light_baking/tests/results_test.cpp)
    target_include_directories(wmoge_light_baking_tests PRIVATE code/dev/light_baking/src generated/include)
    target_compile_definitions(wmoge_light_baking_tests PRIVATE
        WG_TEST_SHADER_FOLDER="${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders")
    target_link_libraries(wmoge_light_baking_tests PRIVATE
        wmoge::material_tools wmoge::shader_tools wmoge::mesh_tools wmoge::texture_tools wmoge::scene_tools
        wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools wmoge::reflection wmoge::schema_tools
        wmoge_compiler wmoge::deps::gtest_main)
    wmoge_link_plugins(wmoge_light_baking_tests light_baking rhi_vulkan)
    _wmoge_exclude_from_shipping(wmoge_light_baking_tests)
    add_test(NAME wmoge_light_baking_tests COMMAND wmoge_light_baking_tests)
    if(_multi)
        set_tests_properties(wmoge_light_baking_tests PROPERTIES DISABLED "$<CONFIG:Shipping>")
    endif()
endif()
