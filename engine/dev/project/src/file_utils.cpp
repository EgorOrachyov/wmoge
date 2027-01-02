// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "file_utils_internal.hpp"
#include "log_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/io/path.hpp>

#include <algorithm>

namespace wmoge::project {

    std::vector<std::string> find_files(io::FileSystem& files, const std::string& folder, StringView extension) {
        std::vector<std::string> paths;
        // The file system reports failures other than absence.
        static_cast<void>(files.enumerate(folder, [&](const io::FolderEntry& entry) {
            if (entry.info.type == io::FileType::File && io::get_extension(entry.name) == extension) {
                paths.push_back(folder + (folder.ends_with('/') ? "" : "/") + std::string(entry.name));
            }
        }));
        std::ranges::sort(paths);
        return paths;
    }

    Result<std::string> read_text(io::FileSystem& files, const std::string& path) {
        const Result<io::FileHandle> file = files.open(path);
        WG_TRY(file.status());
        std::string  text(static_cast<usize>(files.get_size(file.value())), '\0');
        const Status status = files.read(file.value(), 0, std::as_writable_bytes(Span<char>(text)));
        files.close(file.value());
        WG_TRY(status);
        return text;
    }

    void report(const serialization_tools::Diagnostics& diagnostics) {
        for (const auto& item : diagnostics.items) {
            const std::string line = item.line ? ":" + std::to_string(item.line) : std::string();
            const char* const mark = item.path.empty() ? "" : ": ";
            WG_LOG_ERROR(LOG_PROJECT, "{}{}: {}{}{}", diagnostics.file, line, item.path, mark, item.message);
        }
    }

} // namespace wmoge::project
