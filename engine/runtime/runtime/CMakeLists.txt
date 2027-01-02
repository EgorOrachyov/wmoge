wmoge_add_module(
    NAME runtime DOMAIN runtime LAYER 4
    PUBLIC_HEADERS
        include/wmoge/runtime/runtime.hpp
        include/wmoge/runtime/runtime_files.hpp
        include/wmoge/runtime/runtime_services.hpp
        include/wmoge/runtime/world_graph.hpp
    PRIVATE_SOURCES
        src/log.cpp
        src/log_internal.hpp
        src/runtime.cpp
        src/runtime_debug_ui.cpp
        src/runtime_files.cpp
        src/runtime_services.cpp
        src/world_graph.cpp
    PUBLIC_DEPS asset core di ecs jobs platform schema world
    PRIVATE_DEPS config debug_draw debug_ui io serialization
    SCHEMAS schemas/runtime_files.wgschema schemas/simulation_settings.wgschema
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_runtime_tests tests/runtime_test.cpp tests/world_graph_test.cpp)
    target_link_libraries(wmoge_runtime_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_runtime_tests COMMAND wmoge_runtime_tests)
endif()
