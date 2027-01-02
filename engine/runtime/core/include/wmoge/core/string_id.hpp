// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <compare>
#include <type_traits>

namespace wmoge {

    /** @brief Case-sensitive FNV-1a identifier. Empty text maps to zero. */
    class StringId {
    public:
        constexpr StringId() noexcept = default;

        constexpr explicit operator bool() const noexcept { return !is_null(); }

        constexpr auto operator<=>(const StringId&) const noexcept = default;

        [[nodiscard]] constexpr u64 hash() const noexcept { return m_hash; }
        [[nodiscard]] constexpr bool is_null() const noexcept { return !m_hash; }

        [[nodiscard]] static constexpr StringId from_hash(u64 hash) noexcept {
            StringId id;
            id.m_hash = hash;
            return id;
        }

        [[nodiscard]] static constexpr StringId from_string(StringView text) noexcept {
            if (text.empty()) {
                return {};
            }

            u64 h = 14695981039346656037ull;
            for (char c : text) {
                h ^= static_cast<u8>(c);
                h *= 1099511628211ull;
            }

            WG_VERIFY(h != 0);
            return from_hash(h);
        }

    private:
        u64 m_hash = 0;
    };

    static_assert(
        sizeof(StringId) == 8 && std::is_standard_layout_v<StringId> && std::is_trivially_copyable_v<StringId>
    );

    consteval StringId operator""_sid(const char* text, usize size) {
        return StringId::from_string({text, size});
    }

} // namespace wmoge
