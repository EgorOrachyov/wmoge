wmoge_add_plugin(
    NAME test_feature DOMAIN dev
    MODULES test_feature
    PRIVATE_SOURCES dev/test_feature/src/test_feature.cpp
    MODULE_DEPS core di plugin schema
    PUBLIC_PLUGIN_DEPS test_base
    SCHEMAS dev/test_feature/schemas/chest.wgschema
)
