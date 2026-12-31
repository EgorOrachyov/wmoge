if(WIN32)
    set(surface_source code/runtime/rhi_vulkan/src/windows/vulkan_surface_windows.cpp)
elseif(APPLE)
    set(surface_source code/runtime/rhi_vulkan/src/macos/vulkan_surface_macos.cpp)
else()
    set(surface_source code/runtime/rhi_vulkan/src/linux/vulkan_surface_linux.cpp)
endif()

wmoge_add_plugin(
    NAME rhi_vulkan DOMAIN runtime
    MODULES rhi_vulkan
    PUBLIC_HEADERS
        code/runtime/rhi_vulkan/include/wmoge/rhi_vulkan/rhi_vulkan_services.hpp
    PRIVATE_SOURCES
        code/runtime/rhi_vulkan/src/rhi_vulkan_plugin.cpp
        code/runtime/rhi_vulkan/src/rhi_vulkan_services.cpp
        code/runtime/rhi_vulkan/src/vulkan_adapter.cpp
        code/runtime/rhi_vulkan/src/vulkan_adapter_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_binding.cpp
        code/runtime/rhi_vulkan/src/vulkan_binding_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_command_buffer.cpp
        code/runtime/rhi_vulkan/src/vulkan_command_buffer_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_context.cpp
        code/runtime/rhi_vulkan/src/vulkan_context_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_conversion.cpp
        code/runtime/rhi_vulkan/src/vulkan_conversion_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_device.cpp
        code/runtime/rhi_vulkan/src/vulkan_device_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_gpu_profiler.cpp
        code/runtime/rhi_vulkan/src/vulkan_gpu_profiler_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_host_allocator.cpp
        code/runtime/rhi_vulkan/src/vulkan_host_allocator_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_log.cpp
        code/runtime/rhi_vulkan/src/vulkan_log_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_native_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_resources_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_retire_queue_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_surface_internal.hpp
        code/runtime/rhi_vulkan/src/vulkan_vma.cpp
        ${surface_source}
    MODULE_DEPS core di plugin rhi schema config
    PRIVATE_EXTERNAL_DEPS vma volk
    SCHEMAS code/runtime/rhi_vulkan/schemas/rhi_vulkan_settings.wgschema
)

if(APPLE)
    target_link_libraries(wmoge_plugin_rhi_vulkan PRIVATE "-framework AppKit" "-framework QuartzCore")
endif()

if(WG_BUILD_TESTS)
    add_executable(wmoge_rhi_vulkan_tests code/runtime/rhi_vulkan/tests/vulkan_device_test.cpp)
    target_link_libraries(wmoge_rhi_vulkan_tests PRIVATE wmoge_compiler wmoge::deps::gtest_main)
    wmoge_link_plugins(wmoge_rhi_vulkan_tests rhi_vulkan)
    add_test(NAME wmoge_rhi_vulkan_tests COMMAND wmoge_rhi_vulkan_tests)
endif()
