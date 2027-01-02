// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/content_index.hpp>
#include <wmoge/asset_tools/importer.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ddc/cache.hpp>
#include <wmoge/ddc/file_hashes.hpp>
#include <wmoge/ddc/manifest_builder.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/jobs/job_system.hpp>

#include <string>
#include <vector>

namespace wmoge::cooking {

    struct CookerDesc {
        io::FileSystem&                       files;
        jobs::JobSystem&                      jobs; ///< Must allow blocking file access.
        const asset_tools::AssetTypeRegistry& types;
        const asset_tools::ImporterRegistry&  importers;
        const ProcessorRegistry&              processors;
        const asset_tools::ContentIndex&      index;
        const ddc::Cache&                     cache;
        ddc::FileHashes&                      hashes;
        std::string                           target{};             ///< Platform that uses the result.
        bool                                  check_blocks = false; ///< Read cached data completely to find damage.
        GpuWorker*                            gpu = nullptr; ///< Without it, results that need a GPU must be cached.
    };

    struct CookResult {
        std::vector<ddc::CookedEntry> entries{};        ///< Roots and everything they reference, sorted by ID.
        usize                         cooked_count = 0; ///< Assets that were not in the cache.
        usize                         reused_count = 0;
    };

    /**
     * @brief Cook the roots with everything they reference on the workers of the job system.
     * Call it on the main thread. Independent assets continue after a failure, so that all problems are reported
     * together, sorted by file. Return false if there are any.
     */
    [[nodiscard]] bool cook_assets(
        const CookerDesc&                  desc,
        const std::vector<asset::AssetId>& roots,
        CookResult&                        out_result,
        asset_tools::ProblemList&          out_problems
    );

} // namespace wmoge::cooking
