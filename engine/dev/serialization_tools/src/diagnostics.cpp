// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization_tools/diagnostics.hpp>

#include <utility>

namespace wmoge::serialization_tools {

    void Diagnostics::add(u32 line, std::string path, std::string message) {
        items.push_back({line, std::move(path), std::move(message)});
    }

    std::string Diagnostics::to_string() const {
        std::string text;
        for (const Diagnostic& item : items) {
            text += file.empty() ? "object" : file;
            if (item.line) {
                text += ":" + std::to_string(item.line);
            }

            text += ": error: ";
            if (!item.path.empty()) {
                text += item.path + ": ";
            }

            text += item.message + "\n";
        }

        return text;
    }

} // namespace wmoge::serialization_tools
