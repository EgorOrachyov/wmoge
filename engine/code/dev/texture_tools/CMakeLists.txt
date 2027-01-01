wmoge_add_module(
    NAME texture_tools DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/texture_tools/image.hpp
        include/wmoge/texture_tools/texture_compiler.hpp
        include/wmoge/texture_tools/texture_types.hpp
    PRIVATE_SOURCES
        generated/src/registration.generated.cpp
        generated/src/texture_import.generated.cpp
        src/hdr_reader.cpp
        src/image.cpp
        src/image_readers_internal.hpp
        src/inflate.cpp
        src/png_reader.cpp
        src/texture_compiler.cpp
        src/texture_types.cpp
        src/tga_reader.cpp
    PUBLIC_DEPS asset_tools cooking core math reflection render schema schema_tools serialization_tools
    PRIVATE_EXTERNAL_DEPS cmp_core
    SCHEMAS schemas/texture_import.wgschema
)
target_include_directories(wmoge_module_texture_tools PUBLIC generated/include)

if(WG_BUILD_TESTS)
    add_subdirectory(tests)
endif()
