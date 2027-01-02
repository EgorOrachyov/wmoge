wmoge_add_module(
    NAME mesh_tools DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/mesh_tools/mesh_compiler.hpp
        include/wmoge/mesh_tools/mesh_types.hpp
    PRIVATE_SOURCES
        generated/src/mesh_import.generated.cpp
        generated/src/registration.generated.cpp
        src/mesh_compiler.cpp
        src/mesh_source.cpp
        src/mesh_source_internal.hpp
        src/mesh_tangents.cpp
        src/mesh_types.cpp
    PUBLIC_DEPS asset_tools cooking core math reflection render schema schema_tools serialization_tools
    PRIVATE_EXTERNAL_DEPS assimp mikktspace
    SCHEMAS schemas/mesh_import.wgschema
)
target_include_directories(wmoge_module_mesh_tools PUBLIC generated/include)

if(WG_BUILD_TESTS)
    add_subdirectory(tests)
endif()
