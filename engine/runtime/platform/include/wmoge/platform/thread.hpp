// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::platform {

    /** @brief Scheduling request. A denied request leaves the thread at normal priority. */
    enum class ThreadPriority : u8 {
        Low,
        Normal,
        High,
        Realtime, ///< Reserved for dedicated audio.
    };

    using ThreadFunction = void (*)(void* context);

    /** @brief Startup parameters. The context must live until Thread::join returns. */
    struct ThreadDesc {
        StringView     name;           ///< Up to Thread::MAX_NAME_SIZE bytes, copied.
        usize          stack_size = 0; ///< Bytes, rounded up to native limits. Zero selects 1 MiB.
        ThreadPriority priority   = ThreadPriority::Normal;
        ThreadFunction function   = nullptr;
        void*          context    = nullptr;
    };

    struct ThreadRunner;

    /**
     * @brief Owns one native thread. Destruction before join is fatal in every build.
     * One thread at a time may start, join or destroy it.
     */
    class Thread {
    public:
        static constexpr usize MAX_NAME_SIZE = 63;

        Thread() noexcept = default;
        WG_ENGINE_API ~Thread();

        Thread(const Thread&)            = delete;
        Thread& operator=(const Thread&) = delete;

        /** @brief Return SystemError if the OS refuses. A joined thread can start again. */
        WG_ENGINE_API Status start(const ThreadDesc& desc) noexcept;

        /** @brief Wait for the function to return. Signal it to stop first. */
        WG_ENGINE_API void join() noexcept;

        /** @brief Whether join is still required. */
        [[nodiscard]] bool is_joinable() const noexcept { return m_joinable; }

    private:
        friend struct ThreadRunner;

        FixedString<MAX_NAME_SIZE> m_name;
        ThreadPriority             m_priority = ThreadPriority::Normal;
        ThreadFunction             m_function = nullptr;
        void*                      m_context  = nullptr;
        uptr                       m_native   = 0;
        bool                       m_joinable = false;
    };

    /** @brief Native identifier shown by debuggers and crash reports. */
    [[nodiscard]] WG_ENGINE_API u64 get_current_thread_id() noexcept;

} // namespace wmoge::platform
