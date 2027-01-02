wmoge_add_module(
    NAME simulation DOMAIN runtime LAYER 4
    PUBLIC_HEADERS
        include/wmoge/simulation/input.hpp
        include/wmoge/simulation/rendering.hpp
        include/wmoge/simulation/simulation_debug_ui.hpp
        include/wmoge/simulation/simulation_systems.hpp
        include/wmoge/simulation/transforms.hpp
    PRIVATE_SOURCES
        src/input.cpp
        src/lifetime.cpp
        src/environment.cpp
        src/post_process.cpp
        src/rendering.cpp
        src/systems_internal.hpp
        src/simulation_debug_ui.cpp
        src/simulation_systems.cpp
        src/transforms.cpp
    PUBLIC_DEPS core ecs input math render schema world
    PRIVATE_DEPS debug_draw debug_ui di
    SCHEMAS schemas/components.wgschema
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_simulation_tests tests/environment_test.cpp tests/input_test.cpp tests/post_process_test.cpp tests/rendering_test.cpp tests/transforms_test.cpp)
    target_link_libraries(wmoge_simulation_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_simulation_tests COMMAND wmoge_simulation_tests)
endif()
