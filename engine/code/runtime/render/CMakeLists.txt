wmoge_add_module(
    NAME render DOMAIN runtime LAYER 3
    PUBLIC_HEADERS
        include/wmoge/render/debug_view.hpp
        include/wmoge/render/frame_packet.hpp
        include/wmoge/render/frame_renderer.hpp
        include/wmoge/render/mesh_data.hpp
        include/wmoge/render/render_scene.hpp
        include/wmoge/render/render_services.hpp
        include/wmoge/render/render_system.hpp
        include/wmoge/render/render_types.hpp
        include/wmoge/render/renderer.hpp
        include/wmoge/render/texture_data.hpp
    PRIVATE_SOURCES
        src/assets/effect_assets.cpp
        src/assets/effect_assets_internal.hpp
        src/assets/geometry.cpp
        src/assets/geometry_internal.hpp
        src/assets/material_loader.cpp
        src/assets/material_loader_internal.hpp
        src/assets/materials.cpp
        src/assets/materials_internal.hpp
        src/assets/range_allocator.cpp
        src/assets/mesh_loader.cpp
        src/assets/mesh_loader_internal.hpp
        src/assets/range_allocator_internal.hpp
        src/assets/screen_effects.cpp
        src/assets/screen_effects_internal.hpp
        src/assets/streaming.cpp
        src/assets/streaming_internal.hpp
        src/assets/texture_loader.cpp
        src/assets/texture_loader_internal.hpp
        src/assets/textures.cpp
        src/assets/textures_internal.hpp
        src/debug/debug_draw_pass.cpp
        src/debug/debug_draw_pass_internal.hpp
        src/debug/debug_state_internal.hpp
        src/debug/debug_ui_pass.cpp
        src/debug/debug_ui_pass_internal.hpp
        src/debug/debug_view_pass.cpp
        src/debug/debug_view_pass_internal.hpp
        src/debug/render_debug_ui.cpp
        src/debug/scene_shapes.cpp
        src/debug/scene_shapes_internal.hpp
        src/frame_renderer.cpp
        src/log.cpp
        src/log_internal.hpp
        src/passes/ambient_occlusion_pass.cpp
        src/passes/ambient_occlusion_pass_internal.hpp
        src/passes/bloom_pass.cpp
        src/passes/bloom_pass_internal.hpp
        src/passes/decal_pass.cpp
        src/passes/decal_pass_internal.hpp
        src/passes/depth_of_field_pass.cpp
        src/passes/depth_of_field_pass_internal.hpp
        src/passes/depth_pyramid_pass.cpp
        src/passes/depth_pyramid_pass_internal.hpp
        src/passes/draw_lists.cpp
        src/passes/draw_lists_internal.hpp
        src/passes/exposure_pass.cpp
        src/passes/exposure_pass_internal.hpp
        src/passes/fake_light_pass.cpp
        src/passes/fake_light_pass_internal.hpp
        src/passes/flare_pass.cpp
        src/passes/flare_pass_internal.hpp
        src/passes/frame_build.cpp
        src/passes/frame_build_internal.hpp
        src/passes/gbuffer_pass.cpp
        src/passes/gbuffer_pass_internal.hpp
        src/passes/lighting_pass.cpp
        src/passes/lighting_pass_internal.hpp
        src/passes/motion_blur_pass.cpp
        src/passes/motion_blur_pass_internal.hpp
        src/passes/output_passes.cpp
        src/passes/output_passes_internal.hpp
        src/passes/screen_effect_pass.cpp
        src/passes/screen_effect_pass_internal.hpp
        src/passes/shadow_pass.cpp
        src/passes/shadow_pass_internal.hpp
        src/passes/shadow_views.cpp
        src/passes/shadow_views_internal.hpp
        src/passes/taa_pass.cpp
        src/passes/taa_pass_internal.hpp
        src/passes/view_cells_pass.cpp
        src/passes/view_cells_pass_internal.hpp
        src/passes/view_history.cpp
        src/passes/view_history_internal.hpp
        src/passes/visibility_pass.cpp
        src/passes/visibility_pass_internal.hpp
        src/pipelines.cpp
        src/pipelines_internal.hpp
        src/quality.cpp
        src/quality_internal.hpp
        src/render_services.cpp
        src/render_system.cpp
        src/renderers/renderer.cpp
        src/renderers/renderer_deferred.cpp
        src/renderers/renderer_deferred_internal.hpp
        src/renderers/renderer_preview.cpp
        src/renderers/renderer_preview_internal.hpp
        src/scene/draw_groups.cpp
        src/scene/draw_groups_internal.hpp
        src/scene/frame_packet.cpp
        src/scene/handle_table_internal.hpp
        src/scene/record_upload.cpp
        src/scene/record_upload_internal.hpp
        src/scene/render_scene.cpp
        src/scene/scene_lights.cpp
        src/scene/scene_lights_internal.hpp
        src/scene/scene_objects_internal.hpp
        src/scene/scene_state.cpp
        src/scene/scene_state_internal.hpp
        src/scene/shadow_cache.cpp
        src/scene/shadow_cache_internal.hpp
        src/scene/slot_allocator_internal.hpp
        src/system_state_internal.hpp
    PUBLIC_DEPS asset core debug_draw debug_ui di math rdg rhi schema
    PRIVATE_DEPS jobs shader
    SCHEMAS schemas/effects.wgschema schemas/material.wgschema schemas/mesh.wgschema schemas/post_process.wgschema
        schemas/renderer_settings.wgschema schemas/screen_effect.wgschema schemas/shader_graph.wgschema
        schemas/texture.wgschema
)

# Layouts of the engine shaders.
target_include_directories(wmoge_module_render PRIVATE "${wmoge_SOURCE_DIR}/engine/generated/include")

if(WG_BUILD_TESTS)
    add_executable(wmoge_render_tests
        tests/render_system_test.cpp
        tests/shadow_cache_test.cpp
        # These parts are internal and not exported from the shared engine.
        src/passes/shadow_views.cpp
        src/scene/scene_lights.cpp
        src/scene/shadow_cache.cpp)
    target_include_directories(wmoge_render_tests PRIVATE "${wmoge_SOURCE_DIR}/engine/generated/include")
    target_link_libraries(wmoge_render_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_render_tests COMMAND wmoge_render_tests)
endif()
