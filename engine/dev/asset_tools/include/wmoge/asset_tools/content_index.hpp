// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/asset_tools/asset_type_registry.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>
#include <wmoge/serialization_tools/document.hpp>

#include <map>
#include <string>
#include <vector>

namespace wmoge::asset_tools {

    /** @brief What the index knows about an asset file. */
    struct ContentEntry {
        asset::AssetId                  id{};
        std::string                     type{};
        std::string                     path{}; ///< Virtual path.
        u64                             size          = 0;
        i64                             modified_time = 0;
        serialization_tools::ImportInfo import{}; ///< Empty for assets that were not imported.
        std::vector<asset::AssetId>     references{};
    };

    /** @brief All problems, grouped by file. */
    using ProblemList = std::vector<serialization_tools::Diagnostics>;

    /** @brief Local index of all asset files. It can be deleted at any time. */
    class ContentIndex {
    public:
        /**
         * @brief Use the index of an earlier run. A missing, damaged or outdated file gives an empty index.
         * Call `scan` afterwards.
         */
        void load(io::FileSystem& files, StringView path);
        [[nodiscard]] Status save(io::FileSystem& files, StringView path) const;

        /**
         * @brief Update the index from the asset folders of all content roots. Reads only new and changed files.
         * Files with problems are left out. Return false after adding a report for each of them and for each ID that
         * several files share and for each file or reference that breaks an `AssetPlacement`.
         */
        [[nodiscard]] bool scan(
            io::FileSystem&                 files,
            const AssetTypeRegistry&        types,
            const std::vector<std::string>& roots, ///< Names of the content roots, such as `project`.
            ProblemList&                    out_problems
        );

        [[nodiscard]] const ContentEntry* find(asset::AssetId id) const noexcept;
        [[nodiscard]] const ContentEntry* find_path(StringView path) const noexcept;

        /** @brief Return the assets that reference this one. */
        [[nodiscard]] std::vector<asset::AssetId> find_users(asset::AssetId id) const;

        /** @brief Return all assets by their path. */
        [[nodiscard]] const std::map<std::string, ContentEntry, std::less<>>& get_entries() const noexcept {
            return m_entries;
        }

        /** @brief Return the number of files that the last scan had to read. */
        [[nodiscard]] usize get_read_count() const noexcept { return m_read_count; }

    private:
        std::map<std::string, ContentEntry, std::less<>> m_entries;
        std::map<asset::AssetId, const ContentEntry*>    m_by_id;
        usize                                            m_read_count = 0;
    };

} // namespace wmoge::asset_tools
