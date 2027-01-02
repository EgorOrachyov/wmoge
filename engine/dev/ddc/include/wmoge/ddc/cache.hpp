// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ddc/cooked_file.hpp>
#include <wmoge/io/file_system.hpp>

#include <string>

namespace wmoge::ddc {

    /**
     * @brief Folder with cooked assets, found by the hash of everything that affects them.
     * Use it from any thread. It can be deleted while no tool runs.
     */
    class Cache {
    public:
        /** @param folder Virtual path of the folder, created when needed. */
        Cache(io::FileSystem& files, std::string folder)
            : m_files(files),
              m_folder(std::move(folder)) {}

        [[nodiscard]] std::string get_path(const Fingerprint& key) const;

        /**
         * @brief Open the entry with this key. Return NotFound if it is missing, damaged or outdated.
         * @param check_blocks Also read and check the compressed data.
         */
        [[nodiscard]] Status find(const Fingerprint& key, bool check_blocks, CookedTable& out_table) const;

        [[nodiscard]] Status store(const Fingerprint& key, Span<const byte> file) const;

    private:
        io::FileSystem& m_files;
        std::string     m_folder;
    };

} // namespace wmoge::ddc
