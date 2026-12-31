wmoge_add_module(
    NAME world DOMAIN runtime LAYER 4
    PUBLIC_HEADERS
        include/wmoge/world/object_id.hpp
    PRIVATE_SOURCES
        src/object_id.cpp
    PUBLIC_DEPS core math schema
    SCHEMAS schemas/scene_data.wgschema
)
