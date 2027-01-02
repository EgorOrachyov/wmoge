// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/crash_handler.hpp>

#include "crash_handler_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/emergency.hpp>
#include <wmoge/core/environment.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/thread.hpp>

#include <atomic>
#include <charconv>
#include <cstring>

#if defined(__has_feature)
    #if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
        #define WG_DETAIL_HAS_SANITIZER 1
    #endif
#elif defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    #define WG_DETAIL_HAS_SANITIZER 1
#endif
#ifndef WG_DETAIL_HAS_SANITIZER
    #define WG_DETAIL_HAS_SANITIZER 0
#endif

namespace wmoge::platform {

    namespace {

        constexpr bool     HAS_SANITIZER = WG_DETAIL_HAS_SANITIZER != 0;
        constexpr Duration REPORT_WAIT   = std::chrono::seconds(1);

        constinit std::atomic<bool> is_installed{false};
        constinit std::atomic<u64>  reporting_thread{0};
        constinit std::atomic<bool> is_reported{false};
        constinit u64               engine_base = 0;

        /** @brief Bounded text without locks, locales or allocation. */
        class CrashText {
        public:
            void append(StringView text) noexcept {
                const usize space = sizeof(m_buffer) - m_size;
                const usize count = text.size() < space ? text.size() : space;
                std::memcpy(m_buffer + m_size, text.data(), count);
                m_size += count;
            }

            void append_number(StringView label, u64 value, int base) noexcept {
                char       digits[20];
                const auto end = std::to_chars(digits, digits + sizeof(digits), value, base).ptr;
                append(label);
                append({digits, static_cast<usize>(end - digits)});
            }

            [[nodiscard]] StringView view() const noexcept { return {m_buffer, m_size}; }

        private:
            char  m_buffer[512];
            usize m_size = 0;
        };

    } // namespace

    void report_crash(const CrashReport& report) noexcept {
        const u64 thread = get_current_thread_id();
        u64       owner  = 0;
        if (!reporting_thread.compare_exchange_strong(owner, thread)) {
            const TimePoint limit = Clock::now() + REPORT_WAIT;
            while (owner != thread && !is_reported.load() && Clock::now() < limit) {
                sleep_until(Clock::now() + std::chrono::milliseconds(1));
            }

            return;
        }

        CrashText text;
        text.append("WMOGE crash: ");
        text.append(report.fault);
        text.append_number(" (0x", report.code, 16);
        text.append_number(") [thread ", thread, 10);
        text.append("]");
        if (report.has_address) {
            text.append_number(" address 0x", report.address, 16);
        }

        text.append_number(" instruction 0x", report.instruction, 16);
        text.append_number(" engine base 0x", engine_base, 16);
        report_emergency(text.view());
        is_reported.store(true);
    }

    void install_crash_handler() noexcept {
        WG_VERIFY(!is_installed.exchange(true), "Install the crash handler once");
        if constexpr (!HAS_SANITIZER) {
            engine_base = native::install_crash_handler();
        }
    }

} // namespace wmoge::platform

#undef WG_DETAIL_HAS_SANITIZER
