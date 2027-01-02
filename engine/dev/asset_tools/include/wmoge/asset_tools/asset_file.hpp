// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/asset_tools/asset_type_registry.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/document.hpp>

#include <string>
#include <vector>

namespace wmoge::asset_tools {

    /** @brief Folder with asset files inside a content root. */
    inline constexpr StringView ASSETS_FOLDER = "assets";

    [[nodiscard]] Status read_file(io::FileSystem& files, StringView path, std::vector<byte>& out_data);

    /** @brief Return the virtual path of a location in the content root that contains another file. */
    [[nodiscard]] std::string resolve_path(StringView file_in_root, StringView location);

    /** @brief Return a random ID for a new asset. */
    [[nodiscard]] asset::AssetId generate_asset_id();

    /** @brief Parsed asset file. */
    class AssetFile {
    public:
        /**
         * @brief Read and parse a file and check its type, ID and extension.
         * Return false after adding all problems to the diagnostics. The type registry must outlive the file.
         */
        [[nodiscard]] bool read(
            io::FileSystem&                   files,
            const AssetTypeRegistry&          types,
            StringView                        path,
            serialization_tools::Diagnostics& diagnostics
        );

        [[nodiscard]] const std::string& get_path() const noexcept { return m_path; }
        [[nodiscard]] asset::AssetId get_id() const noexcept { return asset::AssetId(m_document.id()); }
        [[nodiscard]] const AssetType& get_type() const noexcept { return *m_type; }
        [[nodiscard]] const serialization_tools::Document& get_document() const noexcept { return m_document; }

    private:
        std::string                   m_path;
        const AssetType*              m_type = nullptr;
        serialization_tools::Document m_document;
    };

} // namespace wmoge::asset_tools
