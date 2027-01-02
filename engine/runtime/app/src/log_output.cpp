// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_output_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>

#include <chrono>
#include <cstdio>
#include <cstring>

namespace wmoge::app {

    namespace {

        constexpr auto       WRITE_INTERVAL = std::chrono::milliseconds(50);
        constexpr StringView LOG_FOLDER     = "cache:/logs";
        constexpr StringView LOG_EXTENSION  = ".log";
        constexpr usize      TIME_SIZE      = 19; ///< Characters of `20261231_235959_999`.

        using FileName = FixedString<256>;
        using FilePath = FixedString<io::MAX_PATH_SIZE>;

        [[nodiscard]] StringView to_string(LogLevel level) noexcept {
            switch (level) {
                case LogLevel::Info:
                    return "info";
                case LogLevel::Warning:
                    return "warning";
                case LogLevel::Error:
                    break;
            }

            return "error";
        }

        /** @brief File names contain the start time in UTC, so they sort by age. */
        [[nodiscard]] Status make_file_name(StringView program, FileName& out_name) noexcept {
            using namespace std::chrono;
            const auto           now = floor<milliseconds>(system_clock::now());
            const auto           day = floor<days>(now);
            const year_month_day date(day);
            const hh_mm_ss       time(now - day);
            return try_format_to(
                out_name,
                "{}_{:04}{:02}{:02}_{:02}{:02}{:02}_{:03}{}",
                program,
                static_cast<int>(date.year()),
                static_cast<u32>(date.month()),
                static_cast<u32>(date.day()),
                time.hours().count(),
                time.minutes().count(),
                time.seconds().count(),
                time.subseconds().count(),
                LOG_EXTENSION
            );
        }

        /** @brief Exclude files of programs whose name only starts with the name of this one. */
        [[nodiscard]] bool is_log_of(StringView program, StringView file) noexcept {
            return file.size() == program.size() + 1 + TIME_SIZE + LOG_EXTENSION.size() && file.starts_with(program)
                   && file[program.size()] == '_' && file.ends_with(LOG_EXTENSION);
        }

        void remove_old_files(io::FileSystem& files, StringView program) noexcept {
            for (;;) {
                FileName     oldest;
                u32          count  = 0;
                const Status status = files.enumerate(LOG_FOLDER, [&](const io::FolderEntry& entry) {
                    if (entry.info.type == io::FileType::File && is_log_of(program, entry.name)) {
                        if (count++ == 0 || entry.name < oldest.view()) {
                            oldest.assign(entry.name);
                        }
                    }
                });
                if (!status || count < LogOutput::MAX_FILES) {
                    return;
                }

                FilePath path;
                // Another running instance may still use the file.
                if (!try_format_to(path, "{}/{}", LOG_FOLDER, oldest) || !files.remove_file(path)) {
                    return;
                }
            }
        }

    } // namespace

    Status LogOutput::start() noexcept {
        m_buffer = try_allocate_storage<char>(m_allocator, BUFFER_SIZE, WG_ALLOC_META("log buffer"));
        if (!m_buffer) {
            return StatusCode::OutOfMemory;
        }

        WG_TRY(log::initialize({.allocator = m_allocator, .sink = *this}));
        const Status status = m_thread.start({
            .name     = "log",
            .priority = platform::ThreadPriority::Low,
            .function = &LogOutput::run,
            .context  = this,
        });
        if (!status) {
            log::shutdown();
        }

        return status;
    }

    void LogOutput::open_file(io::FileSystem& files, StringView program) noexcept {
        remove_old_files(files, program);

        FileName name;
        FilePath path;
        Status   status = make_file_name(program, name);
        if (status) {
            status = try_format_to(path, "{}/{}", LOG_FOLDER, name);
        }

        io::FileWriter file;
        if (status) {
            Result<io::FileWriter> result = files.open_writer(path, io::WriterMode::Create);
            status                        = result.status();
            if (result) {
                file = std::move(result.value());
            }
        }

        if (!status) {
            WG_LOG_WARNING(LOG_APP, "Cannot create a log file: {}. Messages appear only in the console", status);
        }

        const std::lock_guard lock(m_mutex);
        m_file  = std::move(file);
        m_state = status ? FileState::Open : FileState::Closed;
        if (m_lost != 0) {
            char line[128];
            append(format_to(line, "warning app: {} messages before this file was open are missing\n", m_lost));
        }
    }

    void LogOutput::close_file() noexcept {
        const std::lock_guard lock(m_mutex);
        write_messages();
        static_cast<void>(m_file.close());
        m_state       = FileState::Closed;
        m_buffer_size = 0;
    }

    void LogOutput::stop() noexcept {
        if (m_thread.is_joinable()) {
            {
                const std::lock_guard lock(m_mutex);
                m_is_stopping = true;
            }

            m_wake.notify_one();
            m_thread.join();
            log::shutdown();
            std::fflush(stdout);
        }

        m_allocator.deallocate(m_buffer);
        m_buffer      = nullptr;
        m_buffer_size = 0;
        m_state       = FileState::Closed;
    }

    void LogOutput::write(const LogMessage& message) noexcept {
        char                     buffer[1024];
        const Result<StringView> line =
            try_format_to(buffer, "{} {}: {}\n", to_string(message.level), message.category, message.text);
        // Only an extremely long category name does not fit.
        write_line(line ? line.value() : message.text);
    }

    void LogOutput::run(void* context) noexcept {
        auto&            output = *static_cast<LogOutput*>(context);
        std::unique_lock lock(output.m_mutex);
        while (!output.m_is_stopping) {
            output.m_wake.wait_for(lock, WRITE_INTERVAL, [&] { return output.m_is_stopping; });
            output.write_messages();
        }
    }

    void LogOutput::write_messages() noexcept {
        log::flush();
        if (const u64 dropped = log::dropped_messages(); dropped != m_dropped) {
            char             buffer[128];
            const StringView line = format_to(buffer, "warning app: {} messages were dropped\n", dropped - m_dropped);
            m_dropped             = dropped;
            write_line(line);
        }

        std::fflush(stdout);
        write_buffer();
    }

    void LogOutput::write_buffer() noexcept {
        if (m_state != FileState::Open || m_buffer_size == 0) {
            return;
        }

        // The writer reports its failure to the log, which continues in the console.
        if (!m_file.write(std::as_bytes(Span<const char>(m_buffer, m_buffer_size)))) {
            static_cast<void>(m_file.close());
            m_state = FileState::Closed;
        }

        m_buffer_size = 0;
    }

    void LogOutput::write_line(StringView line) noexcept {
        std::fwrite(line.data(), 1, line.size(), stdout);
        append(line);
    }

    void LogOutput::append(StringView line) noexcept {
        if (m_buffer_size + line.size() > BUFFER_SIZE) {
            write_buffer();
        }

        if (m_state == FileState::Closed) {
            return;
        }

        if (m_buffer_size + line.size() > BUFFER_SIZE) {
            ++m_lost;
            return;
        }

        std::memcpy(m_buffer + m_buffer_size, line.data(), line.size());
        m_buffer_size += line.size();
    }

} // namespace wmoge::app
