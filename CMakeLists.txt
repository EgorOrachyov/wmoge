cmake_minimum_required(VERSION 3.28)
project(wmoge LANGUAGES C CXX)

include(cmake/wmoge_options.cmake)
include(cmake/wmoge_platform.cmake)
include(cmake/wmoge_compiler.cmake)
include(cmake/wmoge_module.cmake)
include(cmake/wmoge_modules.cmake)
include(cmake/wmoge_plugin.cmake)
include(cmake/wmoge_project.cmake)
include(cmake/wmoge_shaders.cmake)
include(cmake/wmoge_dependencies.cmake)

if(WG_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(engine/code/runtime/core)
add_subdirectory(engine/code/runtime/math)
add_subdirectory(engine/code/runtime/schema)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT CMAKE_CROSSCOMPILING AND NOT WG_HOST_TOOLS_DIR)
    wmoge_allow_dependencies(schema_tools core)
    add_subdirectory(engine/code/dev/schema_tools)
    add_subdirectory(tools/schema_compiler)
    _wmoge_exclude_from_shipping(wmoge_module_schema_tools wmoge_exe_schema_compiler wmoge_schema_tests
        wmoge_check_generated)
elseif(WG_HOST_TOOLS_DIR)
    add_subdirectory(engine/code/dev/schema_tools)
endif()
add_subdirectory(engine/code/runtime/serialization)
add_subdirectory(engine/code/runtime/di)
add_subdirectory(engine/code/runtime/platform)
add_subdirectory(engine/code/runtime/plugin)
add_subdirectory(engine/code/runtime/debug_ui)
add_subdirectory(engine/code/runtime/debug_draw)
add_subdirectory(engine/code/runtime/io)
add_subdirectory(engine/code/runtime/config)
add_subdirectory(engine/code/runtime/input)
add_subdirectory(engine/code/runtime/jobs)
add_subdirectory(engine/code/runtime/ecs)
add_subdirectory(engine/code/runtime/compression)
add_subdirectory(engine/code/runtime/save)
add_subdirectory(engine/code/runtime/asset)
add_subdirectory(engine/code/runtime/rhi)
add_subdirectory(engine/code/runtime/shader)
add_subdirectory(engine/code/runtime/rdg)
add_subdirectory(engine/code/runtime/render)
add_subdirectory(engine/code/runtime/world)
add_subdirectory(engine/code/runtime/runtime)
add_subdirectory(engine/code/runtime/simulation)
add_subdirectory(engine/code/runtime/app)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT CMAKE_CROSSCOMPILING AND NOT WG_HOST_TOOLS_DIR)
    wmoge_allow_dependencies(reflection core schema schema_tools)
    wmoge_allow_dependencies(serialization_tools core schema serialization reflection)
    add_subdirectory(engine/code/dev/yaml)
    add_subdirectory(engine/code/dev/reflection)
    add_subdirectory(engine/code/dev/serialization_tools)
    _wmoge_exclude_from_shipping(wmoge_yaml wmoge_module_reflection wmoge_module_serialization_tools
        wmoge_serialization_tools_tests)
    wmoge_allow_dependencies(project app core ecs input io jobs plugin runtime schema schema_tools reflection serialization
        serialization_tools)
    add_subdirectory(engine/code/dev/project)
    add_subdirectory(tools/plugin_checker)
    add_subdirectory(tools/project_cooker)
    _wmoge_exclude_from_shipping(wmoge_module_project wmoge_project_tests wmoge_exe_plugin_checker
        wmoge_exe_project_cooker)
    wmoge_allow_dependencies(shader_tools core platform rhi shader)
    add_subdirectory(engine/code/dev/shader_tools)
    add_subdirectory(tools/shader_compiler)
    _wmoge_exclude_from_shipping(wmoge_module_shader_tools wmoge_exe_shader_compiler
        wmoge_shader_tools_tests)
    wmoge_allow_dependencies(ddc asset compression core io schema schema_tools serialization serialization_tools
        reflection)
    wmoge_allow_dependencies(asset_tools asset core io reflection schema schema_tools serialization
        serialization_tools)
    wmoge_allow_dependencies(cooking asset asset_tools compression core ddc io jobs reflection rhi schema schema_tools
        serialization serialization_tools)
    wmoge_allow_dependencies(scene_tools asset asset_tools cooking core ddc io jobs math reflection render schema
        schema_tools serialization serialization_tools simulation world)
    foreach(_module mesh_tools texture_tools)
        wmoge_allow_dependencies(${_module} asset asset_tools cooking core ddc io jobs math reflection render rhi schema
            schema_tools serialization serialization_tools)
    endforeach()
    wmoge_allow_dependencies(material_tools asset asset_tools cooking core ddc io jobs math reflection render rhi schema
        schema_tools serialization serialization_tools shader shader_tools)
    add_subdirectory(engine/code/dev/asset_tools)
    add_subdirectory(engine/code/dev/ddc)
    add_subdirectory(engine/code/dev/cooking)
    add_subdirectory(engine/code/dev/scene_tools)
    add_subdirectory(engine/code/dev/mesh_tools)
    add_subdirectory(engine/code/dev/texture_tools)
    add_subdirectory(engine/code/dev/material_tools)
    _wmoge_exclude_from_shipping(wmoge_module_asset_tools wmoge_module_ddc wmoge_module_cooking
        wmoge_module_scene_tools wmoge_module_mesh_tools wmoge_module_texture_tools wmoge_module_material_tools)
endif()
wmoge_resolve_modules()

if(WG_BUILD_SHARED)
    add_library(wmoge_engine SHARED)
else()
    add_library(wmoge_engine STATIC)
endif()
add_library(wmoge::engine ALIAS wmoge_engine)
set_target_properties(wmoge_engine PROPERTIES EXPORT_NAME engine)
target_compile_features(wmoge_engine PUBLIC cxx_std_20)
wmoge_compose(wmoge_engine runtime)

include(GenerateExportHeader)
generate_export_header(wmoge_engine
    EXPORT_MACRO_NAME WG_ENGINE_API
    EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/generated/common/wmoge/core/export.hpp")
configure_file(cmake/config.hpp.in generated/config.hpp.in @ONLY)
file(GENERATE OUTPUT "${WG_GENERATED}/wmoge/core/config.hpp"
    INPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/config.hpp.in")

add_subdirectory(engine/assets)
add_subdirectory(engine/runtime)
wmoge_add_shaders(engine DIRECTORY engine DECLARATIONS
    shaders/ambient_occlusion_cs.yaml
    shaders/bloom_cs.yaml
    shaders/cloud_noise_cs.yaml
    shaders/cloud_shadow_cs.yaml
    shaders/clouds_cs.yaml
    shaders/color_lut_cs.yaml
    shaders/copy_vs_ps.yaml
    shaders/cull_cs.yaml
    shaders/culling.yaml
    shaders/debug_draw_vs_ps.yaml
    shaders/debug_fog_cs.yaml
    shaders/debug_geometry_vs_ps.yaml
    shaders/debug_histogram_cs.yaml
    shaders/debug_history_cs.yaml
    shaders/debug_sky_cs.yaml
    shaders/debug_texture_cs.yaml
    shaders/debug_ui_vs_ps.yaml
    shaders/debug_view_cs.yaml
    shaders/decals_vs_ps.yaml
    shaders/depth_of_field_cs.yaml
    shaders/depth_pyramid_cs.yaml
    shaders/depth_vs_ps.yaml
    shaders/draw_lists_cs.yaml
    shaders/exposure.yaml
    shaders/exposure_cs.yaml
    shaders/fake_lights_vs_ps.yaml
    shaders/flares.yaml
    shaders/flares_cs.yaml
    shaders/flares_vs_ps.yaml
    shaders/fog_apply_cs.yaml
    shaders/fog_density_cs.yaml
    shaders/fog_light_cs.yaml
    shaders/fog_sum_cs.yaml
    shaders/haze_cs.yaml
    shaders/light_groups_cs.yaml
    shaders/lighting_cs.yaml
    shaders/material_bake_cs.yaml
    shaders/material_forward_vs_ps.yaml
    shaders/material_gbuffer_vs_ps.yaml
    shaders/material_transparent_vs_ps.yaml
    shaders/motion_blur_cs.yaml
    shaders/occluders_cs.yaml
    shaders/reflections_combine_cs.yaml
    shaders/reflections_cs.yaml
    shaders/scene.yaml
    shaders/scene_update_cs.yaml
    shaders/screen_effect_cs.yaml
    shaders/shadow_clear_vs_ps.yaml
    shaders/shadow_vs_ps.yaml
    shaders/sky.yaml
    shaders/sky_cs.yaml
    shaders/sky_cubemap_cs.yaml
    shaders/sky_tables_cs.yaml
    shaders/sky_tiles_cs.yaml
    shaders/taa_cs.yaml
    shaders/tonemap_cs.yaml
    shaders/transparent_cull_cs.yaml
    shaders/upscaler_inputs_cs.yaml
    shaders/view_cells_cs.yaml)
add_subdirectory(plugins/graphics/rhi_vulkan)
add_subdirectory(plugins/graphics/fsr)
if(TARGET wmoge_module_scene_tools)
    add_subdirectory(plugins/graphics/light_baking)
    add_subdirectory(tools/asset_tool) # Uses plugins.
    _wmoge_exclude_from_shipping(wmoge_exe_asset_tool)
endif()
if(WG_BUILD_TESTS)
    add_subdirectory(engine/code/runtime/plugin/tests)
    add_subdirectory(engine/code/runtime/render/tests)
    if(TARGET wmoge_module_cooking)
        add_subdirectory(engine/code/runtime/asset/tests)
        add_subdirectory(engine/code/dev/scene_tools/tests)
        add_subdirectory(engine/code/runtime/world/tests)
    endif()
endif()

if(WG_BUILD_SAMPLES)
    add_executable(wmoge_exe_sample_build samples/build_check/main.cpp)
    set_target_properties(wmoge_exe_sample_build PROPERTIES OUTPUT_NAME wmoge_sample_build)
    target_link_libraries(wmoge_exe_sample_build PRIVATE wmoge::engine wmoge_compiler)

    add_executable(wmoge_exe_sample_windows samples/windows/main.cpp)
    set_target_properties(wmoge_exe_sample_windows PROPERTIES OUTPUT_NAME wmoge_sample_windows)
    target_link_libraries(wmoge_exe_sample_windows PRIVATE wmoge::engine wmoge_compiler)

    add_subdirectory(samples/options)
    if(TARGET wmoge::scene_tools)
        add_subdirectory(samples/streaming)
    endif()

    wmoge_schema_inputs(triangle "${CMAKE_CURRENT_SOURCE_DIR}/samples/triangle" schemas/triangle_settings.wgschema)
    add_executable(wmoge_exe_sample_triangle
        samples/triangle/camera.cpp
        samples/triangle/debug_ui_pass.cpp
        samples/triangle/main.cpp
        samples/triangle/generated/src/registration.generated.cpp
        samples/triangle/generated/src/triangle_settings.generated.cpp)
    set_target_properties(wmoge_exe_sample_triangle PROPERTIES OUTPUT_NAME wmoge_sample_triangle)
    target_include_directories(wmoge_exe_sample_triangle PRIVATE engine/generated/include samples/triangle/generated/include)
    target_link_libraries(wmoge_exe_sample_triangle PRIVATE wmoge_compiler)
    wmoge_link_plugins(wmoge_exe_sample_triangle rhi_vulkan)
    wmoge_add_shaders(triangle DIRECTORY samples/triangle DECLARATIONS shaders/triangle.yaml)

    add_subdirectory(samples/render)
endif()

if(PROJECT_IS_TOP_LEVEL)
    include(cmake/wmoge_install.cmake)
endif()
