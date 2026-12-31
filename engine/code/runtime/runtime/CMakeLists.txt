wmoge_add_module(
    NAME runtime DOMAIN runtime LAYER 4
    PUBLIC_HEADERS
        include/wmoge/runtime/world_graph.hpp
    PRIVATE_SOURCES
        src/world_graph.cpp
    PUBLIC_DEPS core ecs jobs
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_runtime_tests tests/world_graph_test.cpp)
    target_link_libraries(wmoge_runtime_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_runtime_tests COMMAND wmoge_runtime_tests)
endif()
