wmoge_add_module(
    NAME ecs DOMAIN runtime LAYER 2
    PUBLIC_HEADERS
        include/wmoge/ecs/access.hpp
        include/wmoge/ecs/commands.hpp
        include/wmoge/ecs/component.hpp
        include/wmoge/ecs/context.hpp
        include/wmoge/ecs/ecs_services.hpp
        include/wmoge/ecs/entity.hpp
        include/wmoge/ecs/entity_batch.hpp
        include/wmoge/ecs/entity_block.hpp
        include/wmoge/ecs/query.hpp
        include/wmoge/ecs/registry.hpp
        include/wmoge/ecs/storage.hpp
        include/wmoge/ecs/type_mask.hpp
        include/wmoge/ecs/world.hpp
        include/wmoge/ecs/world_definition.hpp
        include/wmoge/ecs/world_run.hpp
    PRIVATE_SOURCES
        src/commands.cpp
        src/context.cpp
        src/ecs_services.cpp
        src/entity_batch.cpp
        src/entity_block.cpp
        src/entity_storage.cpp
        src/entity_storage_internal.hpp
        src/growth_internal.hpp
        src/log.cpp
        src/log_internal.hpp
        src/page_source.cpp
        src/page_source_internal.hpp
        src/record_stream.cpp
        src/record_stream_internal.hpp
        src/registry.cpp
        src/world.cpp
        src/world_definition.cpp
        src/world_run.cpp
        src/world_state_internal.hpp
    PUBLIC_DEPS core di
)

if(WG_BUILD_TESTS)
    add_executable(
        wmoge_ecs_tests
        tests/definition_test.cpp
        tests/ecs_test_utils.hpp
        tests/system_test.cpp
        tests/world_test.cpp
    )
    target_link_libraries(wmoge_ecs_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_ecs_tests COMMAND wmoge_ecs_tests)
endif()
