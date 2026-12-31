wmoge_add_module(
    NAME serialization DOMAIN runtime LAYER 2
    PUBLIC_HEADERS
        include/wmoge/serialization/byte_reader.hpp
        include/wmoge/serialization/byte_writer.hpp
        include/wmoge/serialization/cooked_file.hpp
    PRIVATE_SOURCES
        src/byte_reader.cpp
        src/byte_writer.cpp
        src/cooked_file.cpp
    PUBLIC_DEPS core
    PRIVATE_DEPS schema
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_serialization_tests tests/serialization_test.cpp)
    target_link_libraries(wmoge_serialization_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_serialization_tests COMMAND wmoge_serialization_tests)
endif()
