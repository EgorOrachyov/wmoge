wmoge_add_module(
    NAME reflection DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/reflection/asset_refs.hpp
        include/wmoge/reflection/attributes.hpp
        include/wmoge/reflection/key_builder.hpp
        include/wmoge/reflection/object_view.hpp
    PRIVATE_SOURCES
        src/asset_refs.cpp
        src/attributes.cpp
        src/key_builder.cpp
        src/object_view.cpp
    PUBLIC_DEPS core schema schema_tools
)
