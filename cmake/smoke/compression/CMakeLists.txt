wmoge_add_module(
    NAME compression DOMAIN runtime LAYER 1
    PUBLIC_HEADERS include/wmoge/compression/build_check.hpp
    PRIVATE_SOURCES src/build_check.cpp
    PUBLIC_DEPS core
    PRIVATE_EXTERNAL_DEPS lz4
)
