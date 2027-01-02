wmoge_add_plugin(
    NAME fsr DOMAIN runtime
    MODULES fsr
    PUBLIC_HEADERS
        code/runtime/fsr/include/wmoge/fsr/fsr_upscaler.hpp
    PRIVATE_SOURCES
        code/runtime/fsr/src/fsr_plugin.cpp
        code/runtime/fsr/src/fsr_upscaler.cpp
        code/runtime/fsr/src/fsr_upscaler_internal.hpp
    MODULE_DEPS core debug_ui plugin rdg render rhi shader
)
target_include_directories(wmoge_plugin_fsr PRIVATE generated/include)

wmoge_add_shaders(fsr DIRECTORY . INCLUDES ../../../deps/fidelityfx/gpu DECLARATIONS
    shaders/fsr.yaml
    shaders/fsr_changes_cs.yaml
    shaders/fsr_clear_cs.yaml
    shaders/fsr_combine_cs.yaml
    shaders/fsr_flicker_cs.yaml
    shaders/fsr_prepare_cs.yaml
    shaders/fsr_reactivity_cs.yaml
    shaders/fsr_shading_cs.yaml
    shaders/fsr_sharpen_cs.yaml)

if(WG_BUILD_TESTS)
    set(_render_tests "${wmoge_SOURCE_DIR}/engine/code/runtime/render/tests")
    add_executable(wmoge_fsr_tests tests/fsr_test.cpp "${_render_tests}/image_test.cpp")
    target_include_directories(wmoge_fsr_tests PRIVATE "${_render_tests}")
    target_compile_definitions(wmoge_fsr_tests PRIVATE
        WG_TEST_SHADERS="${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/engine.wgshaders"
        WG_TEST_FSR_SHADERS="${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/fsr.wgshaders")
    target_link_libraries(wmoge_fsr_tests PRIVATE wmoge_compiler wmoge::deps::gtest_main)
    wmoge_link_plugins(wmoge_fsr_tests fsr rhi_vulkan)
    add_test(NAME wmoge_fsr_tests COMMAND wmoge_fsr_tests)
endif()
