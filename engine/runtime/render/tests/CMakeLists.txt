# Images from a real GPU. These tests need the Vulkan plugin, so the root adds them after all plugins.
add_executable(wmoge_render_image_tests debug_passes_test.cpp driver_cache_test.cpp effects_test.cpp image_effects_test.cpp image_test.cpp
    fog_test.cpp sky_test.cpp indirect_light_test.cpp lights_test.cpp renderer_deferred_test.cpp renderer_preview_test.cpp
    screen_effects_test.cpp visibility_test.cpp)
target_compile_definitions(wmoge_render_image_tests PRIVATE
    WG_TEST_SHADERS="${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/engine.wgshaders")
target_link_libraries(wmoge_render_image_tests PRIVATE wmoge_compiler wmoge::deps::gtest_main)
wmoge_link_plugins(wmoge_render_image_tests rhi_vulkan)
if(TARGET wmoge::material_tools)
    # Screen effects are compiled from graphs.
    foreach(_module material_tools shader_tools cooking asset_tools ddc serialization_tools reflection schema_tools)
        target_link_libraries(wmoge_render_image_tests PRIVATE "$<$<NOT:$<CONFIG:Shipping>>:wmoge::${_module}>")
    endforeach()
    target_compile_definitions(wmoge_render_image_tests PRIVATE
        "$<$<NOT:$<CONFIG:Shipping>>:WG_TEST_ENGINE_FOLDER=\"${wmoge_SOURCE_DIR}/engine\">")
endif()
add_test(NAME wmoge_render_image_tests COMMAND wmoge_render_image_tests)

# Cooked meshes and textures on a device without a GPU.
if(TARGET wmoge::mesh_tools)
    add_executable(wmoge_render_asset_tests asset_loading_test.cpp)
    target_link_libraries(wmoge_render_asset_tests PRIVATE
        wmoge::engine wmoge::mesh_tools wmoge::texture_tools wmoge::cooking wmoge::asset_tools wmoge::ddc
        wmoge::serialization_tools wmoge::reflection wmoge::schema_tools wmoge_compiler wmoge::deps::gtest_main)
    target_compile_definitions(wmoge_render_asset_tests PRIVATE
        WG_TEST_SHADERS="${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/engine.wgshaders")
    add_test(NAME wmoge_render_asset_tests COMMAND wmoge_render_asset_tests)
    if(_multi)
        set_tests_properties(wmoge_render_asset_tests PROPERTIES DISABLED "$<CONFIG:Shipping>")
    endif()
endif()
