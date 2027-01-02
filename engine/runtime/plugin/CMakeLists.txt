wmoge_add_module(
    NAME plugin DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/plugin/plugin_context.hpp
        include/wmoge/plugin/plugin_desc.hpp
        include/wmoge/plugin/plugin_manager.hpp
    PRIVATE_SOURCES
        src/log.cpp
        src/log_internal.hpp
        src/plugin_context.cpp
        src/plugin_manager.cpp
        src/plugin_resolver.cpp
        src/plugin_resolver_internal.hpp
    PUBLIC_DEPS core di
    PRIVATE_DEPS platform
)
