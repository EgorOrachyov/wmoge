wmoge_add_module(
    NAME compression DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/compression/codec.hpp
        include/wmoge/compression/compression.hpp
        include/wmoge/compression/high_compression.hpp
    PRIVATE_SOURCES
        src/block_internal.hpp
        src/compression.cpp
        src/high_compression.cpp
    PUBLIC_DEPS core
    PRIVATE_EXTERNAL_DEPS lz4
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_compression_tests
        tests/compression_test.cpp
        tests/malformed_test.cpp)
    target_link_libraries(wmoge_compression_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_compression_tests COMMAND wmoge_compression_tests)
endif()
