wmoge_add_plugin(
    NAME test_panel DOMAIN runtime
    MODULES test_panel
    PRIVATE_SOURCES code/runtime/test_panel/src/test_panel.cpp
    MODULE_DEPS core debug_ui di plugin
)
