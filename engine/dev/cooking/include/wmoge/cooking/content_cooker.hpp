// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/cooking/cooker.hpp>
#include <wmoge/ddc/manifest_builder.hpp>

#include <string>
#include <vector>

namespace wmoge::cooking {

    /** @brief What a tool or the launcher needs to cook a project. */
    struct ContentCookDesc {
        io::FileSystem&                       files;
        jobs::JobSystem&                      jobs; ///< Must allow blocking file access.
        const asset_tools::AssetTypeRegistry& types;
        const asset_tools::ImporterRegistry&  importers;
        const ProcessorRegistry&              processors;
        std::vector<std::string>              content_roots{}; ///< The project first. Its `.wmoge/` holds the cache.
        std::string                           roots_file{};    ///< Path relative to the assets of the project.
        std::string                           target{};        ///< Platform that uses the result.
        bool                                  check_blocks = false; ///< Read cached data completely to find damage.
        GpuWorker*                            gpu = nullptr; ///< Without it, results that need a GPU must be cached.
        std::vector<std::string> scenes{}; ///< Scenes to cook instead of a roots file, relative to `assets/scenes`.
    };

    struct ContentCookResult {
        CookResult                   assets{};
        std::vector<ddc::PublicName> names{};
    };

    /** @brief Return the cache folder of a content root for this file or folder. */
    [[nodiscard]] std::string get_cache_path(StringView content_root, StringView name);

    /** @brief Update the index of the content roots that is kept in the cache folder. Return false for any problem. */
    [[nodiscard]] bool update_index(
        io::FileSystem&                       files,
        const asset_tools::AssetTypeRegistry& types,
        const std::vector<std::string>&       content_roots,
        asset_tools::ContentIndex&            out_index,
        asset_tools::ProblemList&             out_problems
    );

    /**
     * @brief Cook everything that a `.wgroots` file contains.
     * Pass the result to `ddc::CacheSource` or `write_package`. Return false after reporting all problems.
     */
    [[nodiscard]] bool
    cook_content(const ContentCookDesc& desc, ContentCookResult& out_result, asset_tools::ProblemList& out_problems);

} // namespace wmoge::cooking
