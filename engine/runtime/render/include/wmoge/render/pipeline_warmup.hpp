// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_group.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::asset {
    class AssetSource;
} // namespace wmoge::asset

namespace wmoge::render {

    struct RenderSystemDesc;

    /** @brief Identify everything that decides which pipelines a packaged game creates. */
    [[nodiscard]] WG_ENGINE_API Fingerprint
    get_pipeline_key(const asset::AssetSource& source, const RenderSystemDesc& desc) noexcept;

    /**
     * @brief Creates the pipelines of all materials and screen effects of a game once.
     *
     * The driver keeps them in its cache, so levels create theirs quickly. DriverCache saves the result.
     *
     * @par Lifetime
     * Destroy it before the asset system shuts down. Use from the main thread only.
     */
    class PipelineWarmup {
    public:
        WG_ENGINE_API explicit PipelineWarmup(asset::AssetSystem& assets) noexcept;

        /** @brief Continue in every frame after the update of the assets. Frames have to upload textures meanwhile. */
        WG_ENGINE_API void update() noexcept;

        /** @brief Return whether all pipelines were created and released again. */
        [[nodiscard]] bool is_done() const noexcept { return m_is_done; }

        /** @brief Assets that are finished, including failed ones. */
        [[nodiscard]] u32 get_finished_count() const noexcept { return m_finished_count; }
        [[nodiscard]] u32 get_total_count() const noexcept { return m_total_count; }

    private:
        static constexpr usize BATCH_SIZE = 32;

        void finish_batch() noexcept;
        void start_batch() noexcept;

    private:
        asset::AssetSystem&                       m_assets;
        asset::AssetGroup                         m_group;
        FixedArray<asset::AssetIndex, BATCH_SIZE> m_batch;
        u32                                       m_next_asset     = 0;
        u32                                       m_released_count = 0; ///< Assets of finished batches.
        u32                                       m_finished_count = 0;
        u32                                       m_total_count    = 0;
        bool                                      m_is_done        = false;
    };

} // namespace wmoge::render
