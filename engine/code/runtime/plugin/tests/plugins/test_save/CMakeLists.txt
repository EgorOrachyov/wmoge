wmoge_add_plugin(
    NAME test_save DOMAIN runtime
    MODULES test_save
    PRIVATE_SOURCES code/runtime/test_save/src/test_save.cpp
    MODULE_DEPS core di plugin save schema
    SCHEMAS code/runtime/test_save/schemas/quest.wgschema
)
