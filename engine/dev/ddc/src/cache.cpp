// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ddc/cache.hpp>

#include <wmoge/core/try.hpp>

namespace wmoge::ddc {

    std::string Cache::get_path(const Fingerprint& key) const {
        constexpr char DIGITS[] = "0123456789abcdef";
        std::string    name;
        for (const u8 value : key) {
            name += DIGITS[value >> 4];
            name += DIGITS[value & 15];
        }

        // Folders with a few hundred files stay fast on every file system.
        return m_folder + "/" + name.substr(0, 2) + "/" + name + ".wgcooked";
    }

    Status Cache::find(const Fingerprint& key, bool check_blocks, CookedTable& out_table) const {
        const std::string path   = get_path(key);
        Status            status = out_table.read(m_files, path);
        if (status && check_blocks) {
            status =
                out_table.visit_blocks(m_files, path, [](const CookedBlock&, Span<const byte>) { return Status(); });
        }

        const bool is_unusable = status == StatusCode::CorruptData || status == StatusCode::VersionMismatch
                                 || status == StatusCode::EndOfData;
        return is_unusable ? Status(StatusCode::NotFound) : status;
    }

    Status Cache::store(const Fingerprint& key, Span<const byte> file) const {
        return m_files.write_file(get_path(key), file, io::Durability::Rebuildable);
    }

} // namespace wmoge::ddc
