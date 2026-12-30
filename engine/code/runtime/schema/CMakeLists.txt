wmoge_add_module(
    NAME schema DOMAIN runtime LAYER 2
    PUBLIC_HEADERS include/wmoge/schema/schema.hpp
    PRIVATE_SOURCES src/schema.cpp
    PUBLIC_DEPS core di math
)
