wmoge_add_module(
    NAME ddc DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/ddc/cooked_file.hpp
    PRIVATE_SOURCES
        generated/src/cooked_asset.generated.cpp
        generated/src/registration.generated.cpp
        src/cooked_file.cpp
    PUBLIC_DEPS asset core io schema schema_tools
    PRIVATE_DEPS compression reflection serialization serialization_tools
    SCHEMAS schemas/cooked_asset.wgschema
)
target_include_directories(wmoge_module_ddc PUBLIC generated/include)
