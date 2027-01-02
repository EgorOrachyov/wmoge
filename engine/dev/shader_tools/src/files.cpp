// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "files_internal.hpp"

#include <wmoge/core/types.hpp>

#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>

namespace wmoge::shader_tools {

    bool read_file(const std::filesystem::path& path, std::string& out_text) {
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            return false;
        }

        out_text.assign(std::istreambuf_iterator<char>(input), {});
        return !input.bad();
    }

    std::string write_file(const std::filesystem::path& path, const std::string& contents) {
        std::string previous;
        if (read_file(path, previous) && previous == contents) {
            return {};
        }

        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);

        // Several threads and processes can write the same cache file.
        static std::atomic<u32> s_counter = 0;
        const auto              time      = std::chrono::steady_clock::now().time_since_epoch().count();
        std::filesystem::path   temporary = path;
        temporary += "." + std::to_string(time) + "." + std::to_string(s_counter.fetch_add(1)) + ".tmp";
        {
            std::ofstream output(temporary, std::ios::binary);
            output << contents;
            output.close();
            if (!output) {
                std::filesystem::remove(temporary, error);
                return "cannot write " + to_utf8(path);
            }
        }

        std::filesystem::rename(temporary, path, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return "cannot write " + to_utf8(path) + ": " + error.message();
        }

        return {};
    }

    std::string to_utf8(const std::filesystem::path& path) {
        std::error_code     error;
        const auto          absolute = std::filesystem::absolute(path, error).lexically_normal();
        const std::u8string text     = (error ? path : absolute).generic_u8string();
        return {reinterpret_cast<const char*>(text.data()), text.size()};
    }

    std::filesystem::path from_utf8(const std::string& path) {
        return std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size());
    }

} // namespace wmoge::shader_tools
