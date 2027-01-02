wmoge_add_plugin(
    NAME test_base DOMAIN runtime
    MODULES test_base
    PUBLIC_HEADERS runtime/test_base/include/wmoge/test_base/test_base.hpp
    PRIVATE_SOURCES runtime/test_base/src/test_base.cpp
    MODULE_DEPS core di plugin schema
    SCHEMAS runtime/test_base/schemas/item.wgschema
)
