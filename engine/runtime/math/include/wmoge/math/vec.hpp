// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/hash.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/scalar.hpp>

#include <cmath>
#include <concepts>
#include <cstddef>
#include <type_traits>

namespace wmoge {

    /** @brief Component types with an actual consumer. */
    template<typename T>
    concept VecScalar = std::same_as<T, f32> || std::same_as<T, f64> || std::same_as<T, i32> || std::same_as<T, u32>;

    /** @brief Packed vector of two to four components. Arithmetic is component-wise. */
    template<VecScalar T, usize N>
    struct Vec;

    template<VecScalar T>
    struct Vec<T, 2> {
        constexpr Vec() noexcept = default;
        constexpr Vec(T in_x, T in_y) noexcept
            : x(in_x),
              y(in_y) {}

        constexpr explicit Vec(T value) noexcept
            : Vec(value, value) {}

        template<VecScalar U>
        constexpr explicit Vec(const Vec<U, 2>& other) noexcept
            : Vec(static_cast<T>(other.x), static_cast<T>(other.y)) {}

        constexpr bool operator==(const Vec&) const noexcept = default;

        [[nodiscard]] constexpr T& operator[](usize index) noexcept {
            WG_VERIFY(index < 2);
            return index == 0 ? x : y;
        }

        [[nodiscard]] constexpr const T& operator[](usize index) const noexcept {
            WG_VERIFY(index < 2);
            return index == 0 ? x : y;
        }

        T x = T(0);
        T y = T(0);
    };

    template<VecScalar T>
    struct Vec<T, 3> {
        constexpr Vec() noexcept = default;
        constexpr Vec(T in_x, T in_y, T in_z) noexcept
            : x(in_x),
              y(in_y),
              z(in_z) {}

        constexpr explicit Vec(T value) noexcept
            : Vec(value, value, value) {}

        template<VecScalar U>
        constexpr explicit Vec(const Vec<U, 3>& other) noexcept
            : Vec(static_cast<T>(other.x), static_cast<T>(other.y), static_cast<T>(other.z)) {}

        constexpr bool operator==(const Vec&) const noexcept = default;

        [[nodiscard]] constexpr T& operator[](usize index) noexcept {
            WG_VERIFY(index < 3);
            return index == 0 ? x : (index == 1 ? y : z);
        }

        [[nodiscard]] constexpr const T& operator[](usize index) const noexcept {
            WG_VERIFY(index < 3);
            return index == 0 ? x : (index == 1 ? y : z);
        }

        T x = T(0);
        T y = T(0);
        T z = T(0);
    };

    template<VecScalar T>
    struct Vec<T, 4> {
        constexpr Vec() noexcept = default;
        constexpr Vec(T in_x, T in_y, T in_z, T in_w) noexcept
            : x(in_x),
              y(in_y),
              z(in_z),
              w(in_w) {}

        constexpr explicit Vec(T value) noexcept
            : Vec(value, value, value, value) {}

        constexpr Vec(const Vec<T, 3>& xyz, T in_w) noexcept
            : Vec(xyz.x, xyz.y, xyz.z, in_w) {}

        template<VecScalar U>
        constexpr explicit Vec(const Vec<U, 4>& other) noexcept
            : Vec(static_cast<T>(other.x), static_cast<T>(other.y), static_cast<T>(other.z), static_cast<T>(other.w)) {}

        constexpr bool operator==(const Vec&) const noexcept = default;

        [[nodiscard]] constexpr T& operator[](usize index) noexcept {
            WG_VERIFY(index < 4);
            return index < 2 ? (index == 0 ? x : y) : (index == 2 ? z : w);
        }

        [[nodiscard]] constexpr const T& operator[](usize index) const noexcept {
            WG_VERIFY(index < 4);
            return index < 2 ? (index == 0 ? x : y) : (index == 2 ? z : w);
        }

        [[nodiscard]] constexpr Vec<T, 3> xyz() const noexcept { return {x, y, z}; }

        T x = T(0);
        T y = T(0);
        T z = T(0);
        T w = T(0);
    };

    using Vec2  = Vec<f32, 2>;
    using Vec3  = Vec<f32, 3>;
    using Vec4  = Vec<f32, 4>;
    using Vec2d = Vec<f64, 2>;
    using Vec3d = Vec<f64, 3>;
    using Vec4d = Vec<f64, 4>;
    using Vec2i = Vec<i32, 2>;
    using Vec3i = Vec<i32, 3>;
    using Vec4i = Vec<i32, 4>;
    using Vec2u = Vec<u32, 2>;
    using Vec3u = Vec<u32, 3>;
    using Vec4u = Vec<u32, 4>;

    static_assert(sizeof(Vec2) == 8 && sizeof(Vec3) == 12 && sizeof(Vec4) == 16);
    static_assert(sizeof(Vec3d) == 24 && alignof(Vec3) == 4 && alignof(Vec4) == 4 && alignof(Vec3d) == 8);
    static_assert(offsetof(Vec4, y) == 4 && offsetof(Vec4, z) == 8 && offsetof(Vec4, w) == 12);
    static_assert(std::is_trivially_copyable_v<Vec3> && std::is_standard_layout_v<Vec3>);

    namespace math::detail {

        template<VecScalar T, usize N, typename Function>
        constexpr Vec<T, N> map(const Vec<T, N>& v, Function function) noexcept {
            if constexpr (N == 2) {
                return {function(v.x), function(v.y)};
            } else if constexpr (N == 3) {
                return {function(v.x), function(v.y), function(v.z)};
            } else {
                return {function(v.x), function(v.y), function(v.z), function(v.w)};
            }
        }

        template<VecScalar T, usize N, typename Function>
        constexpr Vec<T, N> zip(const Vec<T, N>& a, const Vec<T, N>& b, Function function) noexcept {
            if constexpr (N == 2) {
                return {function(a.x, b.x), function(a.y, b.y)};
            } else if constexpr (N == 3) {
                return {function(a.x, b.x), function(a.y, b.y), function(a.z, b.z)};
            } else {
                return {function(a.x, b.x), function(a.y, b.y), function(a.z, b.z), function(a.w, b.w)};
            }
        }

    } // namespace math::detail

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> operator+(const Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return math::detail::zip(lhs, rhs, [](T a, T b) { return a + b; });
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> operator-(const Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return math::detail::zip(lhs, rhs, [](T a, T b) { return a - b; });
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> operator*(const Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return math::detail::zip(lhs, rhs, [](T a, T b) { return a * b; });
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> operator/(const Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return math::detail::zip(lhs, rhs, [](T a, T b) { return a / b; });
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> operator*(const Vec<T, N>& lhs, std::type_identity_t<T> rhs) noexcept {
        return lhs * Vec<T, N>(rhs);
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> operator*(std::type_identity_t<T> lhs, const Vec<T, N>& rhs) noexcept {
        return Vec<T, N>(lhs) * rhs;
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> operator/(const Vec<T, N>& lhs, std::type_identity_t<T> rhs) noexcept {
        return lhs / Vec<T, N>(rhs);
    }

    template<VecScalar T, usize N>
        requires(!std::same_as<T, u32>)
    [[nodiscard]] constexpr Vec<T, N> operator-(const Vec<T, N>& v) noexcept {
        return math::detail::map(v, [](T a) { return -a; });
    }

    template<VecScalar T, usize N>
    constexpr Vec<T, N>& operator+=(Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return lhs = lhs + rhs;
    }

    template<VecScalar T, usize N>
    constexpr Vec<T, N>& operator-=(Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return lhs = lhs - rhs;
    }

    template<VecScalar T, usize N>
    constexpr Vec<T, N>& operator*=(Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return lhs = lhs * rhs;
    }

    template<VecScalar T, usize N>
    constexpr Vec<T, N>& operator/=(Vec<T, N>& lhs, const Vec<T, N>& rhs) noexcept {
        return lhs = lhs / rhs;
    }

    template<VecScalar T, usize N>
    constexpr Vec<T, N>& operator*=(Vec<T, N>& lhs, std::type_identity_t<T> rhs) noexcept {
        return lhs = lhs * rhs;
    }

    template<VecScalar T, usize N>
    constexpr Vec<T, N>& operator/=(Vec<T, N>& lhs, std::type_identity_t<T> rhs) noexcept {
        return lhs = lhs / rhs;
    }

    /** @brief Mixes integer components in order. */
    template<VecScalar T, usize N>
        requires std::integral<T>
    struct Hash<Vec<T, N>> {
        usize operator()(const Vec<T, N>& v) const noexcept {
            u64 hash = 0;
            for (usize i = 0; i < N; ++i) {
                hash = (hash ^ static_cast<u32>(v[i])) * 0x9E37'79B9'7F4A'7C15ull;
                hash ^= hash >> 32;
            }
            return hash;
        }
    };

} // namespace wmoge

namespace wmoge::math {

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr T dot(const Vec<T, N>& a, const Vec<T, N>& b) noexcept {
        if constexpr (N == 2) {
            return a.x * b.x + a.y * b.y;
        } else if constexpr (N == 3) {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        } else {
            return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
        }
    }

    template<VecScalar T>
    [[nodiscard]] constexpr Vec<T, 3> cross(const Vec<T, 3>& a, const Vec<T, 3>& b) noexcept {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr T length_squared(const Vec<T, N>& v) noexcept {
        return dot(v, v);
    }

    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] T length(const Vec<T, N>& v) noexcept {
        return std::sqrt(dot(v, v));
    }

    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] T distance(const Vec<T, N>& a, const Vec<T, N>& b) noexcept {
        return length(b - a);
    }

    /** @brief Return a unit vector, or nothing when the squared length is zero, subnormal or not finite. */
    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] Optional<Vec<T, N>> try_normalize(const Vec<T, N>& v) noexcept {
        const T squared = dot(v, v);
        if (!detail::is_normal(squared)) {
            return {};
        }
        return v / std::sqrt(squared);
    }

    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] Vec<T, N> normalize_or(const Vec<T, N>& v, const Vec<T, N>& fallback) noexcept {
        return try_normalize(v).value_or(fallback);
    }

    /** @brief Scale to unit length. Input that try_normalize rejects is a programming error. */
    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] Vec<T, N> normalize(const Vec<T, N>& v) noexcept {
        const T squared = dot(v, v);
        WG_ASSERT(detail::is_normal(squared), "Cannot normalize a degenerate vector");
        return v / std::sqrt(squared);
    }

    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] constexpr Vec<T, N> lerp(const Vec<T, N>& a, const Vec<T, N>& b, std::type_identity_t<T> t) noexcept {
        return a * (T(1) - t) + b * t;
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> min(const Vec<T, N>& a, const Vec<T, N>& b) noexcept {
        return detail::zip(a, b, [](T lhs, T rhs) { return rhs < lhs ? rhs : lhs; });
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> max(const Vec<T, N>& a, const Vec<T, N>& b) noexcept {
        return detail::zip(a, b, [](T lhs, T rhs) { return lhs < rhs ? rhs : lhs; });
    }

    template<VecScalar T, usize N>
    [[nodiscard]] constexpr Vec<T, N> clamp(const Vec<T, N>& v, const Vec<T, N>& low, const Vec<T, N>& high) noexcept {
        return min(max(v, low), high);
    }

    template<VecScalar T, usize N>
        requires(!std::same_as<T, u32>)
    [[nodiscard]] constexpr Vec<T, N> abs(const Vec<T, N>& v) noexcept {
        // Subtraction also clears the sign of negative zero.
        return detail::map(v, [](T a) { return a <= T(0) ? T(0) - a : a; });
    }

    /** @brief Mirror an incident vector about a unit normal. */
    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] constexpr Vec<T, N> reflect(const Vec<T, N>& v, const Vec<T, N>& normal) noexcept {
        return v - normal * (T(2) * dot(v, normal));
    }

    namespace detail {

        /** @brief Accepts the drift of accumulated operations, not unnormalized input. */
        [[nodiscard]] constexpr bool is_unit(const Vec3& v) noexcept {
            return math::is_near(math::dot(v, v), 1.0f, 1e-3f);
        }

    } // namespace detail

    /** @brief Compare components with an absolute tolerance. */
    template<VecScalar T, usize N>
        requires std::floating_point<T>
    [[nodiscard]] constexpr bool
    is_near(const Vec<T, N>& a, const Vec<T, N>& b, std::type_identity_t<T> tolerance) noexcept {
        for (usize i = 0; i < N; ++i) {
            if (!is_near(a[i], b[i], tolerance)) {
                return false;
            }
        }
        return true;
    }

} // namespace wmoge::math
