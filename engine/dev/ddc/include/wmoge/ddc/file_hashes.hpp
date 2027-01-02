// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>

#include <map>
#include <mutex>
#include <string>

namespace wmoge::ddc {

    /** @brief Remembers the hashes of files while their size and time stay the same. Use `get` from any thread. */
    class FileHashes {
    public:
        explicit FileHashes(io::FileSystem& files)
            : m_files(files) {}

        FileHashes(const FileHashes&)            = delete;
        FileHashes& operator=(const FileHashes&) = delete;

        /** @brief Use the list of an earlier run. A missing or damaged file gives an empty list. */
        void load(StringView path);

        /** @brief Write the list with all files used since `load`. */
        [[nodiscard]] Status save(StringView path) const;

        /** @brief Return the hash of the contents. Read the file only if it is new or has changed. */
        [[nodiscard]] Status get(StringView path, Fingerprint& out_hash);

        /** @brief Return the number of files that had to be read. */
        [[nodiscard]] usize get_read_count() const;

    private:
        struct Entry {
            u64         size          = 0;
            i64         modified_time = 0;
            Fingerprint hash{};
            bool        is_used = false;
        };

    private:
        io::FileSystem&                           m_files;
        mutable std::mutex                        m_mutex; ///< Protects the fields below.
        std::map<std::string, Entry, std::less<>> m_entries;
        usize                                     m_read_count = 0;
    };

} // namespace wmoge::ddc
