wmoge_add_module(
    NAME asset_tools DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/asset_tools/asset_file.hpp
        include/wmoge/asset_tools/asset_format.hpp
        include/wmoge/asset_tools/asset_type_registry.hpp
        include/wmoge/asset_tools/content_index.hpp
        include/wmoge/asset_tools/importer.hpp
    PRIVATE_SOURCES
        generated/src/index_file.generated.cpp
        generated/src/registration.generated.cpp
        src/asset_file.cpp
        src/asset_type_registry.cpp
        src/content_index.cpp
        src/importer.cpp
    PUBLIC_DEPS asset core io reflection schema_tools serialization_tools
    PRIVATE_DEPS schema
    SCHEMAS schemas/index_file.wgschema
)
target_include_directories(wmoge_module_asset_tools PUBLIC generated/include)
