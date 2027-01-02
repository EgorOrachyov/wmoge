wmoge_add_module(
    NAME world DOMAIN runtime LAYER 4
    PUBLIC_HEADERS
        include/wmoge/world/entity_reference.hpp
        include/wmoge/world/light_group_names.hpp
        include/wmoge/world/object_id.hpp
        include/wmoge/world/region.hpp
        include/wmoge/world/scene_assets.hpp
        include/wmoge/world/spawn.hpp
        include/wmoge/world/world.hpp
        include/wmoge/world/world_clock.hpp
        include/wmoge/world/world_manager.hpp
        include/wmoge/world/world_services.hpp
        include/wmoge/world/world_systems.hpp
    PRIVATE_SOURCES
        src/file_content.cpp
        src/file_content_internal.hpp
        src/log.cpp
        src/log_internal.hpp
        src/object_id.cpp
        src/region_requests_internal.hpp
        src/scene_assets.cpp
        src/spawn.cpp
        src/world.cpp
        src/world_loader.cpp
        src/world_loader_internal.hpp
        src/world_manager.cpp
        src/world_services.cpp
        src/world_systems.cpp
    PUBLIC_DEPS asset core di ecs jobs math schema
    SCHEMAS schemas/scene_data.wgschema
)
