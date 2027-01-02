// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/types.hpp>

#include <bit>
#include <type_traits>

namespace wmoge {

    /**
     * @brief Reproducible PCG32 generator for one user at a time. Unsuitable for security.
     * Its sequences are a versioned contract for procedural content.
     */
    class Random {
    public:
        /** @brief Seed as the reference implementation. Neighboring arguments can give correlated sequences. */
        constexpr Random(u64 seed, u64 stream) noexcept
            : m_increment((stream << 1) | 1) {
            advance();
            m_state += seed;
            advance();
        }

        /** @brief Create a sequence for a stable entity or chunk index. Never pass a worker index. */
        [[nodiscard]] static constexpr Random from_index(u64 seed, u64 index) noexcept {
            const u64 mixed = mix(mix(seed) ^ index);
            return {mixed, mix(mixed)};
        }

        constexpr bool operator==(const Random&) const noexcept = default;

        constexpr u32 next_u32() noexcept {
            const u64 state = m_state;
            advance();
            const u32 shifted = static_cast<u32>(((state >> 18) ^ state) >> 27);
            return std::rotr(shifted, static_cast<int>(state >> 59));
        }

        /** @brief Return an unbiased value below a positive bound. */
        constexpr u32 next_u32(u32 bound) noexcept {
            WG_VERIFY(bound > 0);
            const u32 threshold = (0u - bound) % bound;
            while (true) {
                const u32 value = next_u32();
                if (value >= threshold) {
                    return value % bound;
                }
            }
        }

        /** @brief Return a value from 0 up to but excluding 1. */
        constexpr f32 next_f32() noexcept { return static_cast<f32>(next_u32() >> 8) * 0x1p-24f; }

        /** @brief Return a value between ordered bounds. Rounding may return max. */
        constexpr f32 next_f32(f32 min, f32 max) noexcept {
            WG_ASSERT(min <= max);
            const f32 value = min + (max - min) * next_f32();
            return value < max ? value : max;
        }

    private:
        constexpr void advance() noexcept { m_state = m_state * 6364136223846793005ull + m_increment; }

        /** @brief First SplitMix64 output for a state. */
        static constexpr u64 mix(u64 x) noexcept {
            x += 0x9E37'79B9'7F4A'7C15ull;
            x = (x ^ (x >> 30)) * 0xBF58'476D'1CE4'E5B9ull;
            x = (x ^ (x >> 27)) * 0x94D0'49BB'1331'11EBull;
            return x ^ (x >> 31);
        }

    private:
        u64 m_state = 0;
        u64 m_increment;
    };

    static_assert(sizeof(Random) == 16 && std::is_trivially_copyable_v<Random> && std::is_standard_layout_v<Random>);

} // namespace wmoge
