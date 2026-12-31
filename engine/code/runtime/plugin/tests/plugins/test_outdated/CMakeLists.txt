wmoge_add_plugin(
    NAME test_outdated DOMAIN runtime
    MODULES test_outdated
    PRIVATE_SOURCES code/runtime/test_outdated/src/test_outdated.cpp
    MODULE_DEPS core plugin
)
