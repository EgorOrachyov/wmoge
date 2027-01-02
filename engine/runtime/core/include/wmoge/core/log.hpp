// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/memory/allocator.hpp>

#include <atomic>
#include <cstring>
#include <source_location>
#include <utility>

namespace wmoge {

    /** @brief Ordered log severities used by category and compile-time filtering. */
    enum class LogLevel : u8 {
        Info,
        Warning,
        Error,
    };

    /** @brief Category name must outlive queued messages and all producers. */
    struct LogCategory {
        const StringView      name;                    ///< Static category name.
        std::atomic<bool>     enabled{true};           ///< Runtime switch.
        std::atomic<LogLevel> minimum{LogLevel::Info}; ///< Runtime threshold.
    };

    extern WG_ENGINE_API LogCategory LOG_CORE;

    /** @brief Callback-only views into the current drained record. */
    struct LogMessage {
        LogLevel   level;    ///< Severity at submission.
        StringView category; ///< Borrowed static name.
        StringView text;     ///< Valid during the callback.
#if WG_ENABLE_NON_RETAIL
        std::source_location location;
#endif
    };

    /** @brief Borrowed single-consumer sink. Do not retain message views or log recursively. */
    class LogSink {
    public:
        virtual ~LogSink()                                     = default;
        virtual void write(const LogMessage& message) noexcept = 0;
    };

    /** @brief Both dependencies must outlive shutdown. */
    struct LogDesc {
        Allocator& allocator;       ///< Owns the preallocated ring.
        LogSink&   sink;            ///< Called by the designated consumer.
        usize      capacity = 1024; ///< Maximum queued records.
    };

    namespace log {

        WG_ENGINE_API Status initialize(LogDesc desc) noexcept;
        WG_ENGINE_API void flush() noexcept;
        WG_ENGINE_API void shutdown() noexcept;
        [[nodiscard]] WG_ENGINE_API u64 dropped_messages() noexcept;

        namespace detail {

            /** @brief Owns the queued message text until the consumer drains it. */
            struct Record {
                LogLevel   level;
                StringView category;
#if WG_ENABLE_NON_RETAIL
                std::source_location location;
#endif
                usize size;
                char  text[512];
            };

            WG_ENGINE_API bool accepting(LogLevel level) noexcept;
            WG_ENGINE_API void submit(const Record& record) noexcept;

            inline bool accepts(const LogCategory& category, LogLevel level) noexcept {
                return category.enabled.load(std::memory_order_relaxed)
                       && category.minimum.load(std::memory_order_relaxed) <= level && accepting(level);
            }

            template<typename... Args>
            void write(
                const LogCategory& category,
                LogLevel           level,
#if WG_ENABLE_NON_RETAIL
                std::source_location location,
#endif
                FormatString<Args...> pattern,
                Args&&... args
            ) {
                Record record{};
                record.category = category.name;
                record.level    = level;
#if WG_ENABLE_NON_RETAIL
                record.location = location;
#endif
                record.size = wmoge::detail::write_format(record.text, pattern, std::forward<Args>(args)...);
                if (record.size >= sizeof(record.text)) {
                    usize end = sizeof(record.text) - 4;
                    while (end && (static_cast<u8>(record.text[end]) & 0xc0) == 0x80) {
                        --end;
                    }

                    std::memcpy(record.text + end, "...", 4);
                    record.size = end + 3;
                }

                submit(record);
            }

        } // namespace detail

    } // namespace log

} // namespace wmoge
#if WG_ENABLE_NON_RETAIL
    #define WG_DETAIL_LOG_LOCATION ::std::source_location::current(),
#else
    #define WG_DETAIL_LOG_LOCATION
#endif

/** @brief Filter before evaluating format arguments. */
#define WG_DETAIL_LOG(category, level, ...)                                                                            \
    do {                                                                                                               \
        const auto& wg_detail_category = (category);                                                                   \
        if (::wmoge::log::detail::accepts(wg_detail_category, level)) {                                                \
            ::wmoge::log::detail::write(wg_detail_category, level, WG_DETAIL_LOG_LOCATION __VA_ARGS__);                \
        }                                                                                                              \
    } while (false)
#if WG_ENABLE_LOGGING && WG_LOG_MIN_LEVEL <= 0
    #define WG_LOG_INFO(category, ...) WG_DETAIL_LOG(category, ::wmoge::LogLevel::Info, __VA_ARGS__)
#else
    #define WG_LOG_INFO(...) static_cast<void>(0)
#endif
#if WG_ENABLE_LOGGING && WG_LOG_MIN_LEVEL <= 1
    #define WG_LOG_WARNING(category, ...) WG_DETAIL_LOG(category, ::wmoge::LogLevel::Warning, __VA_ARGS__)
#else
    #define WG_LOG_WARNING(...) static_cast<void>(0)
#endif
#if WG_ENABLE_LOGGING && WG_LOG_MIN_LEVEL <= 2
    #define WG_LOG_ERROR(category, ...) WG_DETAIL_LOG(category, ::wmoge::LogLevel::Error, __VA_ARGS__)
#else
    #define WG_LOG_ERROR(...) static_cast<void>(0)
#endif
