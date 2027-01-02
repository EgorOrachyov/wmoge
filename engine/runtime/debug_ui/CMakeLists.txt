wmoge_add_module(
    NAME debug_ui DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/debug_ui/debug_menu.hpp
        include/wmoge/debug_ui/debug_panel.hpp
        include/wmoge/debug_ui/debug_ui_services.hpp
        include/wmoge/debug_ui/tweakable.hpp
    PRIVATE_SOURCES
        src/debug_menu.cpp
        src/debug_panel.cpp
        src/debug_ui_services.cpp
        src/style_internal.hpp
    PUBLIC_DEPS core di math platform
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_debug_ui_tests tests/debug_menu_test.cpp tests/tweakable_test.cpp)
    target_link_libraries(wmoge_debug_ui_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_debug_ui_tests COMMAND wmoge_debug_ui_tests)
endif()
