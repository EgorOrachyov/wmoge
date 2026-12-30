// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/core/panic.hpp>

#include "emergency_internal.hpp"
#include "native_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/emergency.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <atomic>
#include <charconv>
#include <cstring>

namespace wmoge::detail {

    namespace {

        void claim_fatal_path() noexcept {
            static std::atomic_flag active;
            if (active.test_and_set(std::memory_order_relaxed)) {
                native::terminate_immediately();
            }
        }

#if WG_ENABLE_ASSERTS
        void
        report(StringView kind, StringView expression, StringView message, std::source_location location) noexcept {
            EmergencyMessage report_text;
            report_text.append("WMOGE ");
            report_text.append(kind);
            report_text.append(" [thread ");
            report_text.number(native::thread_id());
            report_text.append("] ");
            report_text.append(location.file_name());
            report_text.append(":");
            report_text.number(location.line());
            report_text.append(" ");
            report_text.append(expression);
            if (!message.empty()) {
                report_text.append(" - ");
                report_text.append(message);
            }

            report_text.write();
        }
#endif

    } // namespace

#if WG_ENABLE_ASSERTS || WG_ENABLE_MEMORY_TRACKING
    void EmergencyMessage::append(StringView text) noexcept {
        const usize space = sizeof(m_buffer) - m_used - 2;
        const usize count = text.size() < space ? text.size() : space;
        if (count != 0) {
            std::memcpy(m_buffer + m_used, text.data(), count);
            m_used += count;
        }
    }

    void EmergencyMessage::number(u64 value, int base) noexcept {
        char       digits[64];
        const auto result = std::to_chars(digits, digits + sizeof(digits), value, base);
        append(StringView{digits, result.ptr});
    }

    void EmergencyMessage::write() noexcept {
        m_buffer[m_used++] = '\n';
        m_buffer[m_used]   = '\0';
        native::emergency_write(m_buffer, m_used);
        m_used = 0;
    }
#endif

#if WG_ENABLE_ASSERTS
    void debug_break() noexcept {
        native::break_if_attached();
    }

    void report_ensure(StringView expression, StringView message, std::source_location location) noexcept {
        report("Ensure failed", expression, message, location);
    }

    void begin_panic() noexcept {
        claim_fatal_path();
    }

    [[noreturn]] void
    panic(StringView kind, StringView expression, StringView message, std::source_location location) noexcept {
        report(kind, expression, message, location);
        debug_break();
        native::terminate_immediately();
    }
#else
    [[noreturn]] void panic() noexcept {
        claim_fatal_path();
        constexpr char MESSAGE[] = "WMOGE fatal error\n";
        native::emergency_write(MESSAGE, sizeof(MESSAGE) - 1);
        native::terminate_immediately();
    }
#endif

} // namespace wmoge::detail

namespace wmoge {

    void report_emergency(StringView message) noexcept {
        char        text[1024];
        const usize length = message.size() < sizeof(text) ? message.size() : sizeof(text) - 1;
        for (usize i = 0; i < length; ++i) {
            text[i] = message[i];
        }

        text[length] = '\0';
        native::emergency_write(text, length);
    }

} // namespace wmoge
