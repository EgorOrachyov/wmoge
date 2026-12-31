wmoge_add_module(
    NAME cooking DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/cooking/package_writer.hpp
    PRIVATE_SOURCES
        src/package_writer.cpp
    PUBLIC_DEPS asset core io serialization_tools
    PRIVATE_DEPS ddc reflection schema serialization
)
