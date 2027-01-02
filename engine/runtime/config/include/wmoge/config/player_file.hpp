// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/completion.hpp>
#include <wmoge/io/path.hpp>

namespace wmoge::io {
    class AsyncIo;
} // namespace wmoge::io

namespace wmoge::config {

    /** @brief Where a file with choices of the player goes and what it contains. */
    struct PlayerFileDesc {
        StringView  path;               ///< Copied.
        usize       max_size = 0;       ///< Largest text in bytes.
        const void* owner    = nullptr; ///< Passed to `format`.

        /** @brief Write the current text to the buffer and return it. */
        StringView (*format)(const void* owner, Span<char> buffer) noexcept = nullptr;
    };

    /**
     * @brief Replaces a text file of the player in the background. Nothing is allocated after initialization.
     * @par Thread safety
     * Use only the main thread.
     */
    class PlayerFile {
    public:
        PlayerFile(io::AsyncIo& async_io, Allocator& allocator) noexcept
            : m_async_io(async_io),
              m_allocator(allocator) {}
        ~PlayerFile() { shutdown(); }

        PlayerFile(const PlayerFile&)            = delete;
        PlayerFile& operator=(const PlayerFile&) = delete;

        /** @brief Reserve all storage. */
        WG_ENGINE_API Status initialize(const PlayerFileDesc& desc) noexcept;

        /** @brief Wait for a running write and perform an outstanding one. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Replace the file without blocking. During a write, request one more afterwards. */
        WG_ENGINE_API void save() noexcept;

        /**
         * @brief Collect the result of a finished write and start an outstanding one. Call once per frame.
         * Without a free IO request the write stays outstanding.
         */
        WG_ENGINE_API void update() noexcept;

        /** @brief Whether a write is running or outstanding, as of the last update. */
        [[nodiscard]] bool is_saving() const noexcept { return m_writing || m_outstanding; }

        /** @brief Return the result of the last finished write. Failures are logged. */
        [[nodiscard]] Status get_save_status() const noexcept { return m_save_status; }

    private:
        void write() noexcept;
        void finish(const io::Completion& completion) noexcept;

    private:
        io::AsyncIo&                   m_async_io;
        Allocator&                     m_allocator;
        PlayerFileDesc                 m_desc;
        io::CompletionQueue            m_queue;
        FixedString<io::MAX_PATH_SIZE> m_path;
        Span<char>                     m_text; ///< Borrowed by a running write.
        Status                         m_save_status;
        bool                           m_writing     = false;
        bool                           m_outstanding = false; ///< Write once more after the running write.
    };

} // namespace wmoge::config
