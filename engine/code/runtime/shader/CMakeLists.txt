wmoge_add_module(
    NAME shader DOMAIN runtime LAYER 2
    PUBLIC_HEADERS
        include/wmoge/shader/library_format.hpp
        include/wmoge/shader/pass.hpp
        include/wmoge/shader/shader_library.hpp
    PRIVATE_SOURCES
        src/log.cpp
        src/log_internal.hpp
        src/shader_library.cpp
    PUBLIC_DEPS core rhi
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_shader_tests tests/shader_library_test.cpp)
    target_link_libraries(wmoge_shader_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_shader_tests COMMAND wmoge_shader_tests)
endif()
