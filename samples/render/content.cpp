// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "content.hpp"

#ifdef WG_SAMPLE_COOKS_CONTENT

    #include <wmoge/asset_tools/importer.hpp>
    #include <wmoge/cooking/content_cooker.hpp>
    #include <wmoge/core/try.hpp>
    #include <wmoge/ddc/cache_source.hpp>
    #include <wmoge/jobs/job_system.hpp>
    #include <wmoge/material_tools/material_types.hpp>
    #include <wmoge/mesh_tools/mesh_types.hpp>
    #include <wmoge/texture_tools/texture_types.hpp>

    #include <cstdio>

namespace wmoge::sample {

    Status cook_content(io::FileSystem& files, std::unique_ptr<asset::AssetSource>& out_source) {
        const mesh_tools::MeshTypes         mesh_types;
        const texture_tools::TextureTypes   texture_types;
        const material_tools::MaterialTypes material_types;
        asset_tools::AssetTypeRegistry      types;
        asset_tools::ImporterRegistry       importers;
        cooking::ProcessorRegistry          processors;
        serialization_tools::Diagnostics    diagnostics;
        if (!mesh_types.add_to(types, importers, processors, diagnostics)
            || !texture_types.add_to(types, importers, processors, diagnostics)
            || !material_types.add_to(types, processors, diagnostics)) {
            return StatusCode::InvalidArgument;
        }

        jobs::JobSystem     workers;
        jobs::JobSystemDesc desc;
        desc.worker_mode       = jobs::WorkerMode::Shared;
        desc.allow_blocking_io = true;
        WG_TRY(workers.initialize(desc));
        cooking::ContentCookResult content;
        asset_tools::ProblemList   problems;
        const bool                 is_ok = cooking::cook_content(
            {.files         = files,
             .jobs          = workers,
             .types         = types,
             .importers     = importers,
             .processors    = processors,
             .content_roots = {"project", "engine"},
             .roots_file    = "game.wgroots",
             .target        = "sample"},
            content,
            problems
        );
        for (const serialization_tools::Diagnostics& problem : problems) {
            std::printf("%s\n", problem.to_string().c_str());
        }

        if (!is_ok) {
            return StatusCode::CorruptData;
        }

        auto source = std::make_unique<ddc::CacheSource>();
        if (!source->open(content.assets.entries, content.names, diagnostics)) {
            std::printf("%s\n", diagnostics.to_string().c_str());
            return StatusCode::CorruptData;
        }

        out_source = std::move(source);
        return StatusCode::Ok;
    }

} // namespace wmoge::sample

#endif
