// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"

#include <wmoge/asset/asset_source.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/manifest.generated.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/render/pipeline_warmup.hpp>
#include <wmoge/render/render_system.hpp>

#include <algorithm>

namespace wmoge::render {

    namespace {

        [[nodiscard]] bool has_pipelines(const asset::AssetSystem& assets, asset::AssetIndex asset) noexcept {
            const StringId type = assets.get_type(asset);
            return type == schema::AssetTraits<Material>::TYPE || type == schema::AssetTraits<ScreenEffect>::TYPE;
        }

    } // namespace

    Fingerprint get_pipeline_key(const asset::AssetSource& source, const RenderSystemDesc& desc) noexcept {
        const u32   passes = desc.passes.bits();
        Fingerprint key    = compute_fingerprint(std::as_bytes(Span<const u32>(&passes, 1)));
        const auto  add    = [&](const Fingerprint& part) {
            const Fingerprint parts[] = {key, part};
            key                       = compute_fingerprint(std::as_bytes(Span<const Fingerprint>(parts)));
        };
        add(compute_fingerprint(std::as_bytes(Span<const char>(StringView(WG_BUILD_ID)))));
        add(compute_fingerprint(desc.shaders));
        for (const asset::ManifestPackage& package : source.get_manifest().packages.view()) {
            add(package.fingerprint);
        }

        return key;
    }

    PipelineWarmup::PipelineWarmup(asset::AssetSystem& assets) noexcept
        : m_assets(assets),
          m_group(assets) {
        for (u32 i = 0; i < assets.get_asset_count(); ++i) {
            m_total_count += has_pipelines(assets, static_cast<asset::AssetIndex>(i)) ? 1 : 0;
        }
    }

    void PipelineWarmup::update() noexcept {
        if (m_is_done) {
            return;
        }

        WG_PROFILE_SCOPE("PipelineWarmup::update");
        const auto is_loading = [&](asset::AssetIndex asset) {
            return m_assets.get_state(asset) == asset::AssetState::Loading;
        };
        const auto loading = static_cast<u32>(std::ranges::count_if(m_batch, is_loading));
        m_finished_count   = m_released_count + static_cast<u32>(m_batch.size()) - loading;
        if (loading == 0) {
            finish_batch();
            start_batch();
        }

        // The slots and pipelines of earlier batches make room for the next ones.
        m_is_done = m_assets.unload_unused() && m_batch.empty();
    }

    void PipelineWarmup::finish_batch() noexcept {
        for (const asset::AssetIndex asset : m_batch) {
            if (m_assets.get_state(asset) == asset::AssetState::Failed) {
                [[maybe_unused]] char buffer[512];
                WG_LOG_WARNING(LOG_RENDER, "No pipelines in advance: {}", m_assets.format_failure(asset, buffer));
            }
        }

        m_released_count += static_cast<u32>(m_batch.size());
        m_batch.clear();
        m_group.release();
    }

    void PipelineWarmup::start_batch() noexcept {
        for (; m_next_asset < m_assets.get_asset_count() && !m_batch.full(); ++m_next_asset) {
            const auto asset = static_cast<asset::AssetIndex>(m_next_asset);
            if (has_pipelines(m_assets, asset) && m_group.add(asset)) {
                m_batch.push_back(asset);
            }
        }

        // The batch checks each asset, because a group only knows its first failure.
        if (!m_batch.empty()) {
            static_cast<void>(m_group.request());
        }
    }

} // namespace wmoge::render
