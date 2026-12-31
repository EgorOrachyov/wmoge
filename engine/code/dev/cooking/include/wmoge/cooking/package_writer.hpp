// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <string>
#include <vector>

namespace wmoge::cooking {

    /** @brief Combines cooked assets into one package and its manifest. */
    class PackageWriter {
    public:
        /** @brief Add the `.wgcooked` file of an asset, which stays unchanged until `write` returns. */
        void add(std::string cooked_file) { m_files.push_back(std::move(cooked_file)); }

        /** @brief Let code find an asset by a public name. */
        void add_name(std::string name, asset::AssetId asset) { m_names.push_back({std::move(name), asset}); }

        /**
         * @brief Write `<name>.wgpak` and `<name>.wgmanifest` into a folder.
         * Equal assets and names give equal files in any order. Existing files are replaced only after everything
         * was written. Return false after adding all problems to the diagnostics.
         */
        [[nodiscard]] bool write(
            io::FileSystem&                   files,
            StringView                        folder,
            StringView                        name,
            serialization_tools::Diagnostics& diagnostics
        ) const;

    private:
        struct Name {
            std::string    name;
            asset::AssetId asset;
        };

    private:
        std::vector<std::string> m_files;
        std::vector<Name>        m_names;
    };

} // namespace wmoge::cooking
