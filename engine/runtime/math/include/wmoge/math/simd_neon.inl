// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <concepts>
#include <type_traits>

#include <arm_neon.h>

namespace wmoge::simd {

    /** @brief ARM64 NEON backend. Operations follow the scalar reference. */
    inline namespace neon {

        struct Mask4 {
            uint32x4_t value;

            [[nodiscard]] u32 bits() const noexcept {
                alignas(16) constexpr u32 WEIGHTS[4] = {1, 2, 4, 8};
                return vaddvq_u32(vandq_u32(value, vld1q_u32(WEIGHTS)));
            }

            [[nodiscard]] bool any() const noexcept { return vmaxvq_u32(value) != 0; }
            [[nodiscard]] bool all() const noexcept { return vminvq_u32(value) != 0; }
        };

        struct F32x4 {
            float32x4_t value;

            [[nodiscard]] static F32x4 splat(f32 x) noexcept { return {vdupq_n_f32(x)}; }
            [[nodiscard]] static F32x4 set(f32 x, f32 y, f32 z, f32 w) noexcept {
                alignas(16) const f32 lanes[4] = {x, y, z, w};
                return {vld1q_f32(lanes)};
            }
            [[nodiscard]] static F32x4 load_unaligned(const f32* src) noexcept { return {vld1q_f32(src)}; }
            [[nodiscard]] static F32x4 load_aligned(const f32* src) noexcept { return {vld1q_f32(src)}; }
            void store_unaligned(f32* dst) const noexcept { vst1q_f32(dst, value); }
            void store_aligned(f32* dst) const noexcept { vst1q_f32(dst, value); }

            void store3(f32* dst) const noexcept {
                vst1_f32(dst, vget_low_f32(value));
                vst1q_lane_f32(dst + 2, value, 2);
            }
        };

        /** @brief Stores unsigned lanes and reinterprets them for signed operations. */
        template<std::integral T>
        struct IntRegister {
            uint32x4_t value;

            [[nodiscard]] static IntRegister splat(T x) noexcept { return {vdupq_n_u32(static_cast<u32>(x))}; }
            [[nodiscard]] static IntRegister set(T x, T y, T z, T w) noexcept {
                alignas(16) const T lanes[4] = {x, y, z, w};
                return load_unaligned(lanes);
            }
            [[nodiscard]] static IntRegister load_unaligned(const T* src) noexcept {
                return {vld1q_u32(reinterpret_cast<const u32*>(src))};
            }
            [[nodiscard]] static IntRegister load_aligned(const T* src) noexcept { return load_unaligned(src); }
            void store_unaligned(T* dst) const noexcept { vst1q_u32(reinterpret_cast<u32*>(dst), value); }
            void store_aligned(T* dst) const noexcept { store_unaligned(dst); }
        };

        using I32x4 = IntRegister<i32>;
        using U32x4 = IntRegister<u32>;

        [[nodiscard]] inline Mask4 operator&(Mask4 a, Mask4 b) noexcept {
            return {vandq_u32(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 operator|(Mask4 a, Mask4 b) noexcept {
            return {vorrq_u32(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 operator~(Mask4 a) noexcept {
            return {vmvnq_u32(a.value)};
        }

        [[nodiscard]] inline F32x4 operator+(F32x4 a, F32x4 b) noexcept {
            return {vaddq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator-(F32x4 a, F32x4 b) noexcept {
            return {vsubq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator*(F32x4 a, F32x4 b) noexcept {
            return {vmulq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator/(F32x4 a, F32x4 b) noexcept {
            return {vdivq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 operator-(F32x4 a) noexcept {
            return {vnegq_f32(a.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator+(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {vaddq_u32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator-(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {vsubq_u32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator*(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {vmulq_u32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator&(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {vandq_u32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator|(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {vorrq_u32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator^(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {veorq_u32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> operator~(IntRegister<T> a) noexcept {
            return {vmvnq_u32(a.value)};
        }

        template<int Count, std::integral T>
        [[nodiscard]] IntRegister<T> shift_left(IntRegister<T> a) noexcept {
            static_assert(Count > 0 && Count < 32);
            return {vshlq_n_u32(a.value, Count)};
        }

        template<int Count, std::integral T>
        [[nodiscard]] IntRegister<T> shift_right(IntRegister<T> a) noexcept {
            static_assert(Count > 0 && Count < 32);
            if constexpr (std::is_signed_v<T>) {
                return {vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_u32(a.value), Count))};
            } else {
                return {vshrq_n_u32(a.value, Count)};
            }
        }

        [[nodiscard]] inline Mask4 equal(F32x4 a, F32x4 b) noexcept {
            return {vceqq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 less(F32x4 a, F32x4 b) noexcept {
            return {vcltq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline Mask4 less_equal(F32x4 a, F32x4 b) noexcept {
            return {vcleq_f32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] Mask4 equal(IntRegister<T> a, IntRegister<T> b) noexcept {
            return {vceqq_u32(a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] Mask4 less(IntRegister<T> a, IntRegister<T> b) noexcept {
            if constexpr (std::is_signed_v<T>) {
                return {vcltq_s32(vreinterpretq_s32_u32(a.value), vreinterpretq_s32_u32(b.value))};
            } else {
                return {vcltq_u32(a.value, b.value)};
            }
        }

        [[nodiscard]] inline F32x4 select(Mask4 mask, F32x4 a, F32x4 b) noexcept {
            return {vbslq_f32(mask.value, a.value, b.value)};
        }

        template<std::integral T>
        [[nodiscard]] IntRegister<T> select(Mask4 mask, IntRegister<T> a, IntRegister<T> b) noexcept {
            return {vbslq_u32(mask.value, a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 min(F32x4 a, F32x4 b) noexcept {
            return {vminq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 max(F32x4 a, F32x4 b) noexcept {
            return {vmaxq_f32(a.value, b.value)};
        }

        [[nodiscard]] inline F32x4 abs(F32x4 a) noexcept {
            return {vabsq_f32(a.value)};
        }

        [[nodiscard]] inline F32x4 sqrt(F32x4 a) noexcept {
            return {vsqrtq_f32(a.value)};
        }

        [[nodiscard]] inline F32x4 mul_add(F32x4 a, F32x4 b, F32x4 c) noexcept {
            return {vfmaq_f32(c.value, a.value, b.value)};
        }

        [[nodiscard]] inline f32 reduce_add(F32x4 a) noexcept {
            const float32x2_t pairs = vadd_f32(vget_low_f32(a.value), vget_high_f32(a.value));
            return vget_lane_f32(vpadd_f32(pairs, pairs), 0);
        }

        [[nodiscard]] inline f32 reduce_min(F32x4 a) noexcept {
            return vminvq_f32(a.value);
        }

        [[nodiscard]] inline f32 reduce_max(F32x4 a) noexcept {
            return vmaxvq_f32(a.value);
        }

        template<std::integral T>
        [[nodiscard]] T reduce_add(IntRegister<T> a) noexcept {
            return static_cast<T>(vaddvq_u32(a.value));
        }

    } // namespace neon

} // namespace wmoge::simd
