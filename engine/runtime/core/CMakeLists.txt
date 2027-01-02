if(WIN32)
    set(core_native_source src/native_windows.cpp)
else()
    set(core_native_source src/native_posix.cpp)
endif()

if(_wmoge_profile_configs)
    set(profile_dependency tracy)
endif()

wmoge_add_module(
    NAME core DOMAIN runtime LAYER 0
    PUBLIC_HEADERS
        include/wmoge/core/alignment.hpp
        include/wmoge/core/assert.hpp
        include/wmoge/core/checksum.hpp
        include/wmoge/core/containers/array.hpp
        include/wmoge/core/containers/array_buffer.hpp
        include/wmoge/core/containers/array_range.hpp
        include/wmoge/core/containers/bounded_pool.hpp
        include/wmoge/core/containers/completion_queue.hpp
        include/wmoge/core/containers/fixed_array.hpp
        include/wmoge/core/containers/fixed_pool.hpp
        include/wmoge/core/containers/hash_map.hpp
        include/wmoge/core/containers/hash_set.hpp
        include/wmoge/core/containers/hash_table.hpp
        include/wmoge/core/containers/pool.hpp
        include/wmoge/core/containers/pool_base.hpp
        include/wmoge/core/emergency.hpp
        include/wmoge/core/environment.hpp
        include/wmoge/core/execution_context.hpp
        include/wmoge/core/fixed_string.hpp
        include/wmoge/core/flags.hpp
        include/wmoge/core/format.hpp
        include/wmoge/core/handle.hpp
        include/wmoge/core/hash.hpp
        include/wmoge/core/log.hpp
        include/wmoge/core/memory/allocation_meta.hpp
        include/wmoge/core/memory/allocation_stats.hpp
        include/wmoge/core/memory/allocation_tracker.hpp
        include/wmoge/core/memory/allocator.hpp
        include/wmoge/core/memory/linear_allocator.hpp
        include/wmoge/core/memory/memory_block.hpp
        include/wmoge/core/memory/memory_budget.hpp
        include/wmoge/core/memory/memory_domain.hpp
        include/wmoge/core/memory/memory_utils.hpp
        include/wmoge/core/memory/page_allocator.hpp
        include/wmoge/core/memory/pool_allocator.hpp
        include/wmoge/core/memory/scratch_allocator.hpp
        include/wmoge/core/memory/system_allocator.hpp
        include/wmoge/core/numeric.hpp
        include/wmoge/core/optional.hpp
        include/wmoge/core/panic.hpp
        include/wmoge/core/profile.hpp
        include/wmoge/core/result.hpp
        include/wmoge/core/span.hpp
        include/wmoge/core/status.hpp
        include/wmoge/core/string_id.hpp
        include/wmoge/core/string_view.hpp
        include/wmoge/core/try.hpp
        include/wmoge/core/types.hpp
        include/wmoge/core/uuid.hpp
    PRIVATE_SOURCES
        src/checksum.cpp
        src/emergency_internal.hpp
        src/execution_context.cpp
        src/log.cpp
        src/memory/allocation_tracker.cpp
        src/memory/allocation_tracker_internal.hpp
        src/memory/memory_domain.cpp
        src/memory/memory_domain_internal.hpp
        src/memory/page_allocator.cpp
        src/memory/system_allocator.cpp
        src/native_internal.hpp
        ${core_native_source}
        src/panic.cpp
        src/status.cpp
    PRIVATE_EXTERNAL_DEPS magic_enum xxhash
    PUBLIC_EXTERNAL_DEPS fmt unordered_dense ${profile_dependency}
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_core_tests
        tests/allocation_tracker_test.cpp
        tests/assert_test.cpp
        tests/containers_test.cpp
        tests/diagnostics_test.cpp
        tests/fundamentals_test.cpp
        tests/memory_domain_test.cpp
        tests/memory_test.cpp
        tests/result_test.cpp
        tests/storage_test.cpp)
    target_link_libraries(wmoge_core_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_core_tests COMMAND wmoge_core_tests)
endif()
