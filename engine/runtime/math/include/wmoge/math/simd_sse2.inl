// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <concepts>
#include <type_traits>

#include <emmintrin.h>

namespace wmoge::simd {

    /** @brief SSE2 backend. Operations follow the scalar reference. */
    inline namespace sse2 {

        struct Mask4 {
            __m128 value;

            [[nodiscard]] u32 bits() const noexcept { return static_cast<u32>(_mm_movemask_ps(value)); }
            [[nodiscard]] bool any() const noexcept { return bits() != 0; }
            [[nodiscard]] bool all() const noexcept { return bits() == 15; }
        };

        struct F32x4 {
            __m128 value;

            [[nodiscard]] static F32x4 splat(f32 x) noexcept { return {_mm_set1_ps(x)}; }
            [[nodiscard]] static F32x4 set(f32 x, f32 y, f32 z, f32 w) noexcept { return {_mm_setr_ps(x, y, z, w)}; }
            [[nodiscard]] static F32x4 load_unaligned(const f32* src) noexcept { return {_mm_loadu_ps(src)}; }
            [[nodiscard]] static F32x4 load_aligned(const f32* src) noexcept { return {_mm_load_ps(src)}; }
            void store_unaligned(f32* dst) const noexcept { _mm_storeu_ps(dst, value); }
            void store_aligned(f32* dst) const noexcept { _mm_store_ps(dst, value); }

            void store3(f32* dst) const noexcept {
                _mm_storel_pi(reinterpret_cast<__m64*>(dst), value);
                _mm_store_ss(dst + 2, _mm_movehl_ps(value, value));
            }
        };

        template<std::integral T>
        struct IntRegister {
            __m128i value;

            [[nodiscard]] static IntRegister splat(T x) noexcept { return {_mm_set1_epi32(static_cast<i32>(x))}; }
            [[nodiscard]] static IntRegister set(T x, T y, T z, T w) noexcept {
                return {
                    _mm_setr_epi32(static_cast<i32>(x), static_cast<i32>(y), static_cast<i32>(z), static_cast<i32>(w))
                };
            }
            [[nodiscard]] static IntRegister load_unaligned(const T* src) noexcept {
                return {_mm_loadu_si128(reinterpret_cast<const __m128i*>(src))};
            }
            [[nodiscard]] static IntRegister load_aligned(const T* src) noexcept {
                return {_mm_load_si128(reinterpret_cast<const __m128i*>(src))};
            }
            void store_unaligned(T* dst) const noexcept { _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), value); }
            void store_aligned(T* dst) const noexcept { _mm_store_si128(reinterpret_cast<__m128i*>(dst), value); }
        };

        using I32x4 = IntRegister<i32>;
        using U32x4 = IntRegister<u32>;

        [[nodiscard]] inline Mask4 operator&(Mask4 a, Mask4 b) noexcept {
            return {_mm_and_ps(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 operator|(Mask4 a, Mask4 b) noexcept {
            return {_mm_or_ps(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 operator~(Mask4 a) noexcept {
            return {_mm_xor_ps(a.value, _mm_castsi128_ps(_mm_set1_epi32(-1)))};
        }

        [[nodiscard]] inline F32x4 operator+(F32x4 a, F32x4 b) noexcept {
            return {_mm_add_ps(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator-(F32x4 a, F32x4 b) noexcept {
            return {_mm_sub_ps(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator*(F32x4 a, F32x4 b) noexcept {
            return {_mm_mul_ps(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator/(F32x4 a, F32x4 b) noexcept {
            return {_mm_div_ps(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator-(F32x4 a) noexcept {
            return {_mm_xor_ps(a.value, _mm_set1_ps(-0.0f))};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator+(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {_mm_add_epi32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator-(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {_mm_sub_epi32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator*(IntRegister<T> a, IntRegister<T> b) noexcept {
            // SSE2 multiplies only even lanes. The low halves are identical for signed and unsigned input.
            const __m128i even = _mm_mul_epu32(a.value, b.value);
            const __m128i odd  = _mm_mul_epu32(_mm_srli_epi64(a.value, 32), _mm_srli_epi64(b.value, 32));
            return {_mm_unpacklo_epi32(
                _mm_shuffle_epi32(even, _MM_SHUFFLE(0, 0, 2, 0)),
                _mm_shuffle_epi32(odd, _MM_SHUFFLE(0, 0, 2, 0))
            )};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator&(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {_mm_and_si128(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator|(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {_mm_or_si128(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator^(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {_mm_xor_si128(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator~(IntRegister<T> a) noexcept {
            return {_mm_xor_si128(a.value, _mm_set1_epi32(-1))};
        }

        template<int Count, std::integral T>
        [[nodiscard]] IntRegister<T> shift_left(IntRegister<T> a) noexcept {
            static_assert(Count > 0 && Count < 32);
            return {_mm_slli_epi32(a.value, Count)};
        }

        template<int Count, std::integral T>
        [[nodiscard]] IntRegister<T> shift_right(IntRegister<T> a) noexcept {
            static_assert(Count > 0 && Count < 32);
            if constexpr (std::is_signed_v<T>) {
                return {_mm_srai_epi32(a.value, Count)};
            } else {
                return {_mm_srli_epi32(a.value, Count)};
            }
        }

        [[nodiscard]] inline Mask4 equal(F32x4 a, F32x4 b) noexcept {
            return {_mm_cmpeq_ps(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 less(F32x4 a, F32x4 b) noexcept {
            return {_mm_cmplt_ps(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 less_equal(F32x4 a, F32x4 b) noexcept {
            return {_mm_cmple_ps(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] Mask4 equal(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {_mm_castsi128_ps(_mm_cmpeq_epi32(a.value, b.value))};
        }

        template<std::integral T>
        [[nodiscard]] Mask4 less(IntRegister<T> a, IntRegister<T> b) noexcept {
            if constexpr (std::is_signed_v<T>) {
                return {_mm_castsi128_ps(_mm_cmplt_epi32(a.value, b.value))};
            } else {
                // Flipping the top bit maps unsigned order to signed order.
                const __m128i sign = _mm_set1_epi32(static_cast<i32>(0x8000'0000u));
                return {_mm_castsi128_ps(_mm_cmplt_epi32(_mm_xor_si128(a.value, sign), _mm_xor_si128(b.value, sign)))};
            }
        }

        [[nodiscard]] inline F32x4 select(Mask4 mask, F32x4 a, F32x4 b) noexcept {
            return {_mm_or_ps(_mm_and_ps(mask.value, a.value), _mm_andnot_ps(mask.value, b.value))};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> select(Mask4 mask, IntRegister<T> a, IntRegister<T> b) noexcept {
            const __m128i bits = _mm_castps_si128(mask.value);
            return {_mm_or_si128(_mm_and_si128(bits, a.value), _mm_andnot_si128(bits, b.value))};
        }

        [[nodiscard]] inline F32x4 min(F32x4 a, F32x4 b) noexcept {
            return {_mm_min_ps(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 max(F32x4 a, F32x4 b) noexcept {
            return {_mm_max_ps(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 abs(F32x4 a) noexcept {
            return {_mm_andnot_ps(_mm_set1_ps(-0.0f), a.value)};
        }

        [[nodiscard]] inline F32x4 sqrt(F32x4 a) noexcept {
            return {_mm_sqrt_ps(a.value)};
        }

        [[nodiscard]] inline F32x4 mul_add(F32x4 a, F32x4 b, F32x4 c) noexcept {
            return a * b + c;
        }

        [[nodiscard]] inline f32 reduce_add(F32x4 a) noexcept {
            const __m128 pairs = _mm_add_ps(a.value, _mm_movehl_ps(a.value, a.value));
            return _mm_cvtss_f32(_mm_add_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
        }

        [[nodiscard]] inline f32 reduce_min(F32x4 a) noexcept {
            const __m128 pairs = _mm_min_ps(a.value, _mm_movehl_ps(a.value, a.value));
            return _mm_cvtss_f32(_mm_min_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
        }

        [[nodiscard]] inline f32 reduce_max(F32x4 a) noexcept {
            const __m128 pairs = _mm_max_ps(a.value, _mm_movehl_ps(a.value, a.value));
            return _mm_cvtss_f32(_mm_max_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
        }

        template<std::integral T>
        [[nodiscard]] T reduce_add(IntRegister<T> a) noexcept {
            const __m128i pairs = _mm_add_epi32(a.value, _mm_unpackhi_epi64(a.value, a.value));
            return static_cast<T>(_mm_cvtsi128_si32(_mm_add_epi32(pairs, _mm_shuffle_epi32(pairs, 1))));
        }

    } // namespace sse2

} // namespace wmoge::simd
