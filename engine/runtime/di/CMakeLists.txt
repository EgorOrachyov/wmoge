wmoge_add_module(
    NAME di DOMAIN runtime LAYER 0
    PUBLIC_HEADERS
        include/wmoge/di/core_services.hpp
        include/wmoge/di/service_binding.hpp
        include/wmoge/di/service_container.hpp
        include/wmoge/di/service_lifecycle.hpp
        include/wmoge/di/service_registry.hpp
        include/wmoge/di/service_registry.inl
        include/wmoge/di/service_traits.hpp
    PRIVATE_SOURCES
        src/diagnostics_internal.hpp
        src/service_container.cpp
        src/service_graph.cpp
        src/service_graph_internal.hpp
        src/service_lifecycle.cpp
        src/service_registry.cpp
    PUBLIC_DEPS core
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_di_tests
        tests/service_container_test.cpp
        tests/service_lifecycle_test.cpp)
    target_link_libraries(wmoge_di_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_di_tests COMMAND wmoge_di_tests)
endif()
