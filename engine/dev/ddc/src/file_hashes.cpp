// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ddc/file_hashes.hpp>

#include <wmoge/core/try.hpp>
#include <wmoge/ddc/cooked_asset_source.generated.hpp>
#include <wmoge/serialization_tools/block_file.hpp>

#include <vector>

namespace wmoge::ddc {

    namespace {

        [[nodiscard]] Status read_file(io::FileSystem& files, StringView path, std::vector<byte>& out_data) {
            const Result<io::FileHandle> file = files.open(path);
            WG_TRY(file.status());
            out_data.resize(static_cast<usize>(files.get_size(file.value())));
            const Status status = files.read(file.value(), 0, out_data);
            files.close(file.value());
            return status;
        }

    } // namespace

    void FileHashes::load(StringView path) {
        const std::lock_guard lock(m_mutex);
        m_entries.clear();
        std::vector<byte> data;
        if (!read_file(m_files, path, data)) {
            return;
        }

        serialization_tools::BlockFile file;
        const auto                     list = file.open<FileHashList>(data);
        if (!list) {
            return;
        }

        for (const FileHashEntry& item : list.value()->entries) {
            m_entries.insert_or_assign(
                std::string(item.path.begin(), item.path.end()),
                Entry{.size = item.size, .modified_time = item.modified_time, .hash = item.hash}
            );
        }
    }

    Status FileHashes::save(StringView path) const {
        FileHashListSource list;
        {
            const std::lock_guard lock(m_mutex);
            for (const auto& [file, entry] : m_entries) {
                if (entry.is_used) {
                    list.entries.push_back(
                        {.path = file, .size = entry.size, .modified_time = entry.modified_time, .hash = entry.hash}
                    );
                }
            }
        }

        std::vector<byte> data;
        WG_TRY(serialization_tools::build_block_file(reflection::ObjectView(list), data));
        return m_files.write_file(path, data, io::Durability::Rebuildable);
    }

    Status FileHashes::get(StringView path, Fingerprint& out_hash) {
        // A change after this query gives the file a new time, so a hash is never kept for old information.
        const Result<io::FileInfo> info = m_files.get_info(path);
        WG_TRY(info.status());
        {
            const std::lock_guard lock(m_mutex);
            const auto            it = m_entries.find(path);
            if (it != m_entries.end() && it->second.size == info.value().size
                && it->second.modified_time == info.value().modified_time) {
                it->second.is_used = true;
                out_hash           = it->second.hash;
                return {};
            }
        }

        std::vector<byte> data;
        WG_TRY(read_file(m_files, path, data));
        out_hash = compute_fingerprint(data);
        const std::lock_guard lock(m_mutex);
        ++m_read_count;
        m_entries.insert_or_assign(
            std::string(path),
            Entry{
                .size          = info.value().size,
                .modified_time = info.value().modified_time,
                .hash          = out_hash,
                .is_used       = true
            }
        );
        return {};
    }

    usize FileHashes::get_read_count() const {
        const std::lock_guard lock(m_mutex);
        return m_read_count;
    }

} // namespace wmoge::ddc
