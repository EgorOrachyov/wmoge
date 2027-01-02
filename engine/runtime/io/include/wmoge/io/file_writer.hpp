// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::io {

    namespace detail {
        class FileTable;
        struct FileState;
    } // namespace detail

    /**
     * @brief Writes a file piece by piece. An interruption can leave a partial file.
     *
     * @par Lifetime
     * Close or destroy every writer before the file system shuts down.
     *
     * @par Thread safety
     * All operations block. Use one thread at a time.
     */
    class FileWriter {
    public:
        FileWriter() noexcept = default;
        WG_ENGINE_API ~FileWriter();

        WG_ENGINE_API FileWriter(FileWriter&& other) noexcept;
        WG_ENGINE_API FileWriter& operator=(FileWriter&& other) noexcept;

        FileWriter(const FileWriter&)            = delete;
        FileWriter& operator=(const FileWriter&) = delete;

        /** @brief Write everything or fail. After a failure all further operations return it. */
        WG_ENGINE_API Status write(Span<const byte> data) noexcept;

        /** @brief Force the written data to the device. */
        WG_ENGINE_API Status flush() noexcept;

        /** @brief Close the file and return the first failure of the writer. A closed writer returns Ok. */
        WG_ENGINE_API Status close() noexcept;

        [[nodiscard]] bool is_open() const noexcept { return m_file != nullptr; }

    private:
        friend class FileSystem;

        FileWriter(detail::FileTable& table, detail::FileState& file) noexcept
            : m_table(&table),
              m_file(&file) {}

        detail::FileTable* m_table = nullptr;
        detail::FileState* m_file  = nullptr;
        Status             m_status;
    };

} // namespace wmoge::io
