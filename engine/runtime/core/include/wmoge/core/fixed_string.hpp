// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <cstring>

namespace wmoge {

    /** @brief Inline UTF-8 bytes with one extra terminator. Views borrow this object. */
    template<usize N>
    class FixedString {
    public:
        FixedString() noexcept { m_bytes[0] = '\0'; }
        explicit FixedString(StringView text) noexcept { assign(text); }
        [[nodiscard]] const char* data() const noexcept { return m_bytes; }
        [[nodiscard]] const char* c_str() const noexcept { return data(); }
        [[nodiscard]] StringView view() const noexcept { return {m_bytes, m_size}; }
        operator StringView() const noexcept { return view(); }
        [[nodiscard]] usize size() const noexcept { return m_size; }
        [[nodiscard]] static constexpr usize capacity() noexcept { return N; }
        [[nodiscard]] bool empty() const noexcept { return !m_size; }
        [[nodiscard]] bool full() const noexcept { return m_size == N; }
        bool operator==(StringView other) const noexcept { return view() == other; }

        template<usize M>
        bool operator==(const FixedString<M>& other) const noexcept {
            return view() == other.view();
        }

        void clear() noexcept {
            m_size     = 0;
            m_bytes[0] = '\0';
        }

        bool try_assign(StringView text) noexcept { return write(0, text); }
        bool try_append(StringView text) noexcept { return write(m_size, text); }
        bool try_push_back(char c) noexcept { return try_append({&c, 1}); }
        void assign(StringView text) noexcept { WG_VERIFY(try_assign(text)); }
        void append(StringView text) noexcept { WG_VERIFY(try_append(text)); }
        void push_back(char c) noexcept { WG_VERIFY(try_push_back(c)); }

    private:
        bool write(usize offset, StringView text) noexcept {
            if (text.size() > N - offset) {
                return false;
            }

            if (!text.empty()) {
                std::memmove(m_bytes + offset, text.data(), text.size());
            }

            m_size          = offset + text.size();
            m_bytes[m_size] = '\0';
            return true;
        }

    private:
        usize m_size = 0;
        char  m_bytes[N + 1];
    };

} // namespace wmoge
