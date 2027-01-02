// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_writer.hpp>
#include <wmoge/platform/thread.hpp>

#include <condition_variable>
#include <mutex>

namespace wmoge::io {
    class FileSystem;
} // namespace wmoge::io

namespace wmoge::app {

    /**
     * @brief Writes log messages to the console and a file on its own thread, so other threads never wait for them.
     * Use all functions except `write` from the main thread.
     */
    class LogOutput final : public LogSink {
    public:
        static constexpr usize BUFFER_SIZE = 64 * 1024;
        static constexpr u32   MAX_FILES   = 5; ///< Kept log files of one program, including the current one.

        explicit LogOutput(Allocator& allocator) noexcept
            : m_allocator(allocator) {}
        ~LogOutput() override { stop(); }

        /** @brief Initialize logging and start the thread. */
        [[nodiscard]] Status start() noexcept;

        /** @brief Create a log file in `cache:/logs/` with all earlier messages. Without it, only the console is used. */
        void open_file(io::FileSystem& files, StringView program) noexcept;

        /** @brief Write all messages so far and close the file. The console stays available. */
        void close_file() noexcept;

        /** @brief Write the remaining messages to the console, stop the thread and end logging. */
        void stop() noexcept;

        void write(const LogMessage& message) noexcept override;

    private:
        enum class FileState : u8 {
            Waiting, ///< Messages stay in the buffer.
            Open,
            Closed,
        };

        static void run(void* context) noexcept;
        void write_messages() noexcept; ///< Requires the lock.
        void write_buffer() noexcept;
        void write_line(StringView line) noexcept;
        void append(StringView line) noexcept; ///< Only for the file.

    private:
        Allocator&              m_allocator;
        platform::Thread        m_thread;
        std::mutex              m_mutex; ///< Protects all following members and the queue consumer.
        std::condition_variable m_wake;
        io::FileWriter          m_file;
        char*                   m_buffer      = nullptr;
        usize                   m_buffer_size = 0;
        u64                     m_lost        = 0; ///< Messages that did not fit before the file was open.
        u64                     m_dropped     = 0; ///< Reported losses of the full message queue.
        FileState               m_state       = FileState::Waiting;
        bool                    m_is_stopping = false;
    };

} // namespace wmoge::app
