// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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

#if defined(_MSC_VER)
    #if defined(_CPPUNWIND) || defined(_CPPRTTI)
        #error WMOGE requires exceptions and native RTTI to be disabled
    #endif
#elif defined(__cpp_exceptions) || defined(__cpp_rtti)
    #error WMOGE requires exceptions and native RTTI to be disabled
#endif

namespace wmoge::detail {

    namespace {

        constexpr u32 CONCURRENT_PANIC_WAIT_MS = 1000;

        constinit std::atomic<bool> fatal_path_claimed{false};
        constinit thread_local bool owns_fatal_path = false;

        void claim_fatal_path() noexcept {
            if (owns_fatal_path) {
                native::terminate_immediately();
            }

            if (fatal_path_claimed.exchange(true)) {
                // Let the first thread finish its report. The bound covers a reporter that never completes.
                native::sleep_ms(CONCURRENT_PANIC_WAIT_MS);
                native::terminate_immediately();
            }

            owns_fatal_path = true;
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
        char  text[1024];
        usize length = message.size() < sizeof(text) - 2 ? message.size() : sizeof(text) - 2;
        for (usize i = 0; i < length; ++i) {
            text[i] = message[i];
        }

        text[length++] = '\n';
        text[length]   = '\0';
        native::emergency_write(text, length);
    }

} // namespace wmoge
