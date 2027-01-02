wmoge_add_module(
    NAME asset DOMAIN runtime LAYER 2
    PUBLIC_HEADERS
        include/wmoge/asset/asset_group.hpp
        include/wmoge/asset/asset_loader.hpp
        include/wmoge/asset/asset_services.hpp
        include/wmoge/asset/asset_source.hpp
        include/wmoge/asset/asset_system.hpp
        include/wmoge/asset/asset_types.hpp
        include/wmoge/asset/loader_registry.hpp
        include/wmoge/asset/package_format.hpp
        include/wmoge/asset/package_source.hpp
    PRIVATE_SOURCES
        src/asset_debug_ui.cpp
        src/asset_graph.cpp
        src/asset_graph_internal.hpp
        src/asset_group.cpp
        src/asset_services.cpp
        src/asset_store.cpp
        src/asset_store_internal.hpp
        src/asset_system.cpp
        src/data_loader_internal.hpp
        src/loader_registry.cpp
        src/log.cpp
        src/log_internal.hpp
        src/package_format.cpp
        src/package_source.cpp
        src/staging_arena.cpp
        src/staging_arena_internal.hpp
    PUBLIC_DEPS core di io platform schema
    PRIVATE_DEPS compression debug_ui jobs serialization
    SCHEMAS schemas/manifest.wgschema
)
