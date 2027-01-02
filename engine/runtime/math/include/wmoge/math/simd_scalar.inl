// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/types.hpp>

#include <cmath>
#include <concepts>
#include <type_traits>

namespace wmoge::simd {

    /** @brief Reference backend. Integer lanes wrap. */
    inline namespace scalar {

        /** @brief Lane selection produced by comparisons. */
        struct Mask4 {
            bool lanes[4];

            /** @brief Bit i is set when lane i is selected. */
            [[nodiscard]] u32 bits() const noexcept {
                return (lanes[0] ? 1u : 0u) | (lanes[1] ? 2u : 0u) | (lanes[2] ? 4u : 0u) | (lanes[3] ? 8u : 0u);
            }

            [[nodiscard]] bool any() const noexcept { return bits() != 0; }
            [[nodiscard]] bool all() const noexcept { return bits() == 15; }
        };

        template<typename T>
        struct Register {
            alignas(16) T lanes[4];

            [[nodiscard]] static Register splat(T value) noexcept { return {{value, value, value, value}}; }
            [[nodiscard]] static Register set(T x, T y, T z, T w) noexcept { return {{x, y, z, w}}; }
            [[nodiscard]] static Register load_unaligned(const T* src) noexcept {
                return {{src[0], src[1], src[2], src[3]}};
            }

            /** @brief Requires 16-byte alignment. */
            [[nodiscard]] static Register load_aligned(const T* src) noexcept {
                WG_ASSERT(reinterpret_cast<uptr>(src) % 16 == 0);
                return load_unaligned(src);
            }

            void store_unaligned(T* dst) const noexcept {
                for (usize i = 0; i < 4; ++i) {
                    dst[i] = lanes[i];
                }
            }

            /** @brief Requires 16-byte alignment. */
            void store_aligned(T* dst) const noexcept {
                WG_ASSERT(reinterpret_cast<uptr>(dst) % 16 == 0);
                store_unaligned(dst);
            }

            /** @brief Write the first three lanes without touching the memory after them. */
            void store3(T* dst) const noexcept
                requires std::same_as<T, f32>
            {
                for (usize i = 0; i < 3; ++i) {
                    dst[i] = lanes[i];
                }
            }
        };

        using F32x4 = Register<f32>;
        using I32x4 = Register<i32>;
        using U32x4 = Register<u32>;

        namespace detail {

            template<typename T, typename Function>
            Register<T> zip(const Register<T>& a, const Register<T>& b, Function function) noexcept {
                Register<T> result;
                for (usize i = 0; i < 4; ++i) {
                    if constexpr (std::same_as<T, f32>) {
                        result.lanes[i] = function(a.lanes[i], b.lanes[i]);
                    } else {
                        // Unsigned arithmetic defines the result of overflow.
                        result.lanes[i] =
                            static_cast<T>(function(static_cast<u32>(a.lanes[i]), static_cast<u32>(b.lanes[i])));
                    }
                }
                return result;
            }

            template<typename T, typename Function>
            Mask4 compare(const Register<T>& a, const Register<T>& b, Function function) noexcept {
                Mask4 result;
                for (usize i = 0; i < 4; ++i) {
                    result.lanes[i] = function(a.lanes[i], b.lanes[i]);
                }
                return result;
            }

        } // namespace detail

        [[nodiscard]] inline Mask4 operator&(Mask4 a, Mask4 b) noexcept {
            for (usize i = 0; i < 4; ++i) {
                a.lanes[i] = a.lanes[i] && b.lanes[i];
            }
            return a;
        }

        [[nodiscard]] inline Mask4 operator|(Mask4 a, Mask4 b) noexcept {
            for (usize i = 0; i < 4; ++i) {
                a.lanes[i] = a.lanes[i] || b.lanes[i];
            }
            return a;
        }

        [[nodiscard]] inline Mask4 operator~(Mask4 a) noexcept {
            for (bool& lane : a.lanes) {
                lane = !lane;
            }
            return a;
        }

        template<typename T>
        [[nodiscard]] Register<T> operator+(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::zip(a, b, [](auto x, auto y) { return x + y; });
        }

        template<typename T>
        [[nodiscard]] Register<T> operator-(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::zip(a, b, [](auto x, auto y) { return x - y; });
        }

        template<typename T>
        [[nodiscard]] Register<T> operator*(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::zip(a, b, [](auto x, auto y) { return x * y; });
        }

        [[nodiscard]] inline F32x4 operator/(const F32x4& a, const F32x4& b) noexcept {
            return detail::zip(a, b, [](f32 x, f32 y) { return x / y; });
        }

        [[nodiscard]] inline F32x4 operator-(const F32x4& a) noexcept {
            return F32x4::set(-a.lanes[0], -a.lanes[1], -a.lanes[2], -a.lanes[3]);
        }

        template<std::integral T>
        [[nodiscard]] Register<T> operator&(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::zip(a, b, [](u32 x, u32 y) { return x & y; });
        }

        template<std::integral T>
        [[nodiscard]] Register<T> operator|(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::zip(a, b, [](u32 x, u32 y) { return x | y; });
        }

        template<std::integral T>
        [[nodiscard]] Register<T> operator^(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::zip(a, b, [](u32 x, u32 y) { return x ^ y; });
        }

        template<std::integral T>
        [[nodiscard]] Register<T> operator~(const Register<T>& a) noexcept {
            return a ^ Register<T>::splat(static_cast<T>(~0u));
        }

        /** @brief Shift by 1 to 31 bits. */
        template<int Count, std::integral T>
        [[nodiscard]] Register<T> shift_left(const Register<T>& a) noexcept {
            static_assert(Count > 0 && Count < 32);
            return detail::zip(a, a, [](u32 x, u32) { return x << Count; });
        }

        /** @brief Shift by 1 to 31 bits, copying the sign of I32x4 lanes. */
        template<int Count, std::integral T>
        [[nodiscard]] Register<T> shift_right(const Register<T>& a) noexcept {
            static_assert(Count > 0 && Count < 32);
            return detail::zip(a, a, [](u32 x, u32) { return static_cast<T>(x) >> Count; });
        }

        template<typename T>
        [[nodiscard]] Mask4 equal(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::compare(a, b, [](T x, T y) { return x == y; });
        }

        template<typename T>
        [[nodiscard]] Mask4 less(const Register<T>& a, const Register<T>& b) noexcept {
            return detail::compare(a, b, [](T x, T y) { return x < y; });
        }

        [[nodiscard]] inline Mask4 less_equal(const F32x4& a, const F32x4& b) noexcept {
            return detail::compare(a, b, [](f32 x, f32 y) { return x <= y; });
        }

        /** @brief Take a where the mask is set and b elsewhere. */
        template<typename T>
        [[nodiscard]] Register<T> select(const Mask4& mask, const Register<T>& a, const Register<T>& b) noexcept {
            Register<T> result;
            for (usize i = 0; i < 4; ++i) {
                result.lanes[i] = mask.lanes[i] ? a.lanes[i] : b.lanes[i];
            }
            return result;
        }

        /** @brief The result for NaN lanes differs between backends. */
        [[nodiscard]] inline F32x4 min(const F32x4& a, const F32x4& b) noexcept {
            return detail::zip(a, b, [](f32 x, f32 y) { return x < y ? x : y; });
        }

        /** @brief The result for NaN lanes differs between backends. */
        [[nodiscard]] inline F32x4 max(const F32x4& a, const F32x4& b) noexcept {
            return detail::zip(a, b, [](f32 x, f32 y) { return x > y ? x : y; });
        }

        [[nodiscard]] inline F32x4 abs(const F32x4& a) noexcept {
            return detail::zip(a, a, [](f32 x, f32) { return std::abs(x); });
        }

        [[nodiscard]] inline F32x4 sqrt(const F32x4& a) noexcept {
            return detail::zip(a, a, [](f32 x, f32) { return std::sqrt(x); });
        }

        /** @brief Return a * b + c with one or two roundings. */
        [[nodiscard]] inline F32x4 mul_add(const F32x4& a, const F32x4& b, const F32x4& c) noexcept {
            return a * b + c;
        }

        /** @brief Sum all lanes. The order of additions is (x + z) + (y + w). */
        template<typename T>
        [[nodiscard]] T reduce_add(const Register<T>& a) noexcept {
            if constexpr (std::same_as<T, f32>) {
                return (a.lanes[0] + a.lanes[2]) + (a.lanes[1] + a.lanes[3]);
            } else {
                u32 sum = 0;
                for (const T lane : a.lanes) {
                    sum += static_cast<u32>(lane);
                }
                return static_cast<T>(sum);
            }
        }

        [[nodiscard]] inline f32 reduce_min(const F32x4& a) noexcept {
            return std::fmin(std::fmin(a.lanes[0], a.lanes[1]), std::fmin(a.lanes[2], a.lanes[3]));
        }

        [[nodiscard]] inline f32 reduce_max(const F32x4& a) noexcept {
            return std::fmax(std::fmax(a.lanes[0], a.lanes[1]), std::fmax(a.lanes[2], a.lanes[3]));
        }

    } // namespace scalar

} // namespace wmoge::simd
