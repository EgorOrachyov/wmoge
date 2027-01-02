wmoge_add_module(
    NAME ddc DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/ddc/cache.hpp
        include/wmoge/ddc/cache_source.hpp
        include/wmoge/ddc/cooked_file.hpp
        include/wmoge/ddc/file_hashes.hpp
        include/wmoge/ddc/manifest_builder.hpp
    PRIVATE_SOURCES
        generated/src/cooked_asset.generated.cpp
        generated/src/registration.generated.cpp
        src/cache.cpp
        src/cache_source.cpp
        src/cooked_file.cpp
        src/file_hashes.cpp
        src/manifest_builder.cpp
    PUBLIC_DEPS asset core io schema schema_tools serialization_tools
    PRIVATE_DEPS compression reflection serialization
    SCHEMAS schemas/cooked_asset.wgschema
)
target_include_directories(wmoge_module_ddc PUBLIC generated/include)
