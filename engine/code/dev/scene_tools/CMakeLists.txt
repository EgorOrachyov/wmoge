wmoge_add_module(
    NAME scene_tools DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/scene_tools/component_registry.hpp
        include/wmoge/scene_tools/scene_compiler.hpp
        include/wmoge/scene_tools/scene_document.hpp
        include/wmoge/scene_tools/scene_types.hpp
    PRIVATE_SOURCES
        generated/src/registration.generated.cpp
        generated/src/scene_file.generated.cpp
        src/component_registry.cpp
        src/scene_compiler.cpp
        src/scene_document.cpp
        src/scene_expander.cpp
        src/scene_expander_internal.hpp
        src/scene_format.cpp
        src/scene_format_internal.hpp
        src/scene_processor.cpp
        src/scene_processor_internal.hpp
        src/scene_types.cpp
    PUBLIC_DEPS asset asset_tools cooking core math reflection schema schema_tools serialization_tools world
    PRIVATE_DEPS simulation
    PRIVATE_EXTERNAL_DEPS yaml
    SCHEMAS schemas/scene_file.wgschema
)
target_include_directories(wmoge_module_scene_tools PUBLIC generated/include)
