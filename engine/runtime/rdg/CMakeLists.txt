wmoge_add_module(
    NAME rdg DOMAIN runtime LAYER 3
    PUBLIC_HEADERS
        include/wmoge/rdg/pass.hpp
        include/wmoge/rdg/render_graph.hpp
        include/wmoge/rdg/resources.hpp
    PRIVATE_SOURCES
        src/compiler.cpp
        src/compiler_internal.hpp
        src/graph_internal.hpp
        src/log.cpp
        src/log_internal.hpp
        src/pass.cpp
        src/render_graph.cpp
        src/resource_pool.cpp
        src/resource_pool_internal.hpp
    PUBLIC_DEPS core rhi
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_rdg_tests tests/render_graph_test.cpp)
    target_link_libraries(wmoge_rdg_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_rdg_tests COMMAND wmoge_rdg_tests)
endif()
