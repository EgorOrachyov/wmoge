wmoge_add_module(
    NAME scene_tools DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/scene_tools/component_registry.hpp
        include/wmoge/scene_tools/light_baker.hpp
        include/wmoge/scene_tools/scene_compiler.hpp
        include/wmoge/scene_tools/scene_document.hpp
        include/wmoge/scene_tools/scene_types.hpp
    PRIVATE_SOURCES
        generated/src/light_bake.generated.cpp
        generated/src/registration.generated.cpp
        generated/src/scene_file.generated.cpp
        src/component_registry.cpp
        src/light_bake.cpp
        src/light_bake_internal.hpp
        src/scene_compiler.cpp
        src/scene_document.cpp
        src/scene_expander.cpp
        src/scene_expander_internal.hpp
        src/scene_format.cpp
        src/scene_format_internal.hpp
        src/scene_processor.cpp
        src/scene_processor_internal.hpp
        src/scene_types.cpp
    PUBLIC_DEPS asset asset_tools cooking core math reflection render schema schema_tools serialization_tools simulation world
    PRIVATE_EXTERNAL_DEPS yaml
    SCHEMAS schemas/light_bake.wgschema schemas/scene_file.wgschema
)
target_include_directories(wmoge_module_scene_tools PUBLIC generated/include)
