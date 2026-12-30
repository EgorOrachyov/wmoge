wmoge_add_module(
    NAME rhi DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/rhi/barrier.hpp
        include/wmoge/rhi/command_buffer.hpp
        include/wmoge/rhi/debug_name.hpp
        include/wmoge/rhi/device.hpp
        include/wmoge/rhi/format.hpp
        include/wmoge/rhi/null_device.hpp
        include/wmoge/rhi/pipeline.hpp
        include/wmoge/rhi/resources.hpp
        include/wmoge/rhi/rhi_services.hpp
        include/wmoge/rhi/shader.hpp
        include/wmoge/rhi/stats.hpp
        include/wmoge/rhi/submission.hpp
        include/wmoge/rhi/swapchain.hpp
        include/wmoge/rhi/uploader.hpp
        include/wmoge/rhi/validation.hpp
    PRIVATE_SOURCES
        src/format.cpp
        src/log.cpp
        src/log_internal.hpp
        src/null/null_command_buffer.cpp
        src/null/null_command_buffer_internal.hpp
        src/null/null_device.cpp
        src/null/null_device_internal.hpp
        src/null/null_resources_internal.hpp
        src/resource_pool_internal.hpp
        src/rhi_services.cpp
        src/stats.cpp
        src/upload_queue.cpp
        src/upload_queue_internal.hpp
        src/uploader.cpp
        src/validation.cpp
    PUBLIC_DEPS core di
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_rhi_tests tests/null_device_test.cpp)
    target_link_libraries(wmoge_rhi_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_rhi_tests COMMAND wmoge_rhi_tests)
endif()
