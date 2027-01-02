// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/hash.hpp>
#include <wmoge/core/types.hpp>

#include <bit>

namespace wmoge::ecs {

    /** @brief Number of a registered type. Valid only while the program runs, never saved. */
    using TypeIndex   = u16;
    using ComponentId = TypeIndex;

    inline constexpr TypeIndex   INVALID_TYPE      = 0xffff;
    inline constexpr ComponentId INVALID_COMPONENT = INVALID_TYPE;
    inline constexpr u32         MAX_TYPES         = 256; ///< Limit for each of components, world data and messages.

    /** @brief Set of registered types of one kind. */
    class TypeMask {
        static constexpr u32 WORD_COUNT = MAX_TYPES / 64;

    public:
        constexpr bool operator==(const TypeMask&) const noexcept = default;

        constexpr void set(TypeIndex type) noexcept { m_words[type / 64] |= u64{1} << (type % 64); }
        constexpr void reset(TypeIndex type) noexcept { m_words[type / 64] &= ~(u64{1} << (type % 64)); }

        constexpr void add(const TypeMask& other) noexcept {
            for (u32 i = 0; i < WORD_COUNT; ++i) {
                m_words[i] |= other.m_words[i];
            }
        }

        constexpr void remove(const TypeMask& other) noexcept {
            for (u32 i = 0; i < WORD_COUNT; ++i) {
                m_words[i] &= ~other.m_words[i];
            }
        }

        [[nodiscard]] constexpr bool contains(TypeIndex type) const noexcept {
            return (m_words[type / 64] >> (type % 64)) & 1;
        }

        [[nodiscard]] constexpr bool contains_all(const TypeMask& other) const noexcept {
            for (u32 i = 0; i < WORD_COUNT; ++i) {
                if ((m_words[i] & other.m_words[i]) != other.m_words[i]) {
                    return false;
                }
            }

            return true;
        }

        [[nodiscard]] constexpr bool intersects(const TypeMask& other) const noexcept {
            for (u32 i = 0; i < WORD_COUNT; ++i) {
                if (m_words[i] & other.m_words[i]) {
                    return true;
                }
            }

            return false;
        }

        [[nodiscard]] constexpr u32 count() const noexcept {
            u32 result = 0;
            for (const u64 word : m_words) {
                result += static_cast<u32>(std::popcount(word));
            }

            return result;
        }

        /** @brief Call a function with every type in ascending order. */
        template<typename Function>
        constexpr void for_each(Function&& function) const {
            for (u32 i = 0; i < WORD_COUNT; ++i) {
                for (u64 word = m_words[i]; word; word &= word - 1) {
                    function(static_cast<TypeIndex>(i * 64 + static_cast<u32>(std::countr_zero(word))));
                }
            }
        }

        [[nodiscard]] constexpr u64 hash() const noexcept {
            u64 result = 0;
            for (const u64 word : m_words) {
                result = (result ^ word) * 0x9e3779b97f4a7c15ull;
                result ^= result >> 32;
            }

            return result;
        }

    private:
        u64 m_words[WORD_COUNT] = {};
    };

} // namespace wmoge::ecs

namespace wmoge {

    template<>
    struct Hash<ecs::TypeMask> {
        usize operator()(const ecs::TypeMask& mask) const noexcept { return mask.hash(); }
    };

} // namespace wmoge
