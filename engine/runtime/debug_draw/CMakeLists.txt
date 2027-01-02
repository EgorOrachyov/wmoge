wmoge_add_module(
    NAME debug_draw DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/debug_draw/debug_draw.hpp
        include/wmoge/debug_draw/shapes.hpp
    PRIVATE_SOURCES
        src/debug_draw.cpp
    PUBLIC_DEPS core math
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_debug_draw_tests tests/debug_draw_test.cpp)
    target_link_libraries(wmoge_debug_draw_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_debug_draw_tests COMMAND wmoge_debug_draw_tests)
endif()
