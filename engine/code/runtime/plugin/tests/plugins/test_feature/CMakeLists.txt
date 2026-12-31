wmoge_add_plugin(
    NAME test_feature DOMAIN dev
    MODULES test_feature
    PRIVATE_SOURCES code/dev/test_feature/src/test_feature.cpp
    MODULE_DEPS core di plugin
    PRIVATE_PLUGIN_DEPS test_base
)
