wmoge_add_module(
    NAME math DOMAIN runtime LAYER 0
    PUBLIC_HEADERS
        include/wmoge/math/affine.hpp
        include/wmoge/math/batch.hpp
        include/wmoge/math/color.hpp
        include/wmoge/math/geometry.hpp
        include/wmoge/math/intersection.hpp
        include/wmoge/math/mat.hpp
        include/wmoge/math/projection.hpp
        include/wmoge/math/quat.hpp
        include/wmoge/math/random.hpp
        include/wmoge/math/scalar.hpp
        include/wmoge/math/simd.hpp
        include/wmoge/math/simd_neon.inl
        include/wmoge/math/simd_scalar.inl
        include/wmoge/math/simd_sse2.inl
        include/wmoge/math/transform.hpp
        include/wmoge/math/vec.hpp
    PRIVATE_SOURCES
        src/batch.cpp
        src/color.cpp
        src/geometry.cpp
        src/projection.cpp
        src/quat.cpp
        src/transform.cpp
    PUBLIC_DEPS core
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_math_tests
        tests/geometry_test.cpp
        tests/random_color_test.cpp
        tests/simd_test.cpp
        tests/transform_test.cpp
        tests/vec_test.cpp)
    target_link_libraries(wmoge_math_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_math_tests COMMAND wmoge_math_tests)
endif()
