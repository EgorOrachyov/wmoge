# Images from a real GPU. These tests need the Vulkan plugin, so the root adds them after all plugins.
add_executable(wmoge_render_image_tests image_test.cpp renderer_preview_test.cpp)
target_compile_definitions(wmoge_render_image_tests PRIVATE
    WG_TEST_SHADERS="${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/engine.wgshaders")
target_link_libraries(wmoge_render_image_tests PRIVATE wmoge_compiler wmoge::deps::gtest_main)
wmoge_link_plugins(wmoge_render_image_tests rhi_vulkan)
add_test(NAME wmoge_render_image_tests COMMAND wmoge_render_image_tests)
