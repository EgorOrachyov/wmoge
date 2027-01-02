// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/light_probes.generated.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/uploader.hpp>

namespace wmoge::render::detail {

    /** @brief Buffer that the uploader fills. */
    struct ProbeUpload {
        enum class Stage : u8 {
            Running,
            Done,
            Failed,
        };

        Handle<LightProbes> owner; ///< Null if the asset is gone.
        rhi::BufferHandle   buffer;
        Stage               stage = Stage::Running;
    };

    /** @brief Baked light of one volume. */
    struct LightProbesRecord {
        Vec3u                              counts; ///< Probes along the axes of the volume.
        FixedArray<u8, LightGroups::COUNT> groups;
        rhi::BufferHandle                  buffer; ///< Null until the upload has finished.
        rhi::StagingHandle                 block;  ///< Filled, but not submitted.
        Handle<ProbeUpload>                upload;
        rdg::BufferRef                     ref; ///< Valid in `ref_frame`.
        u32                                ref_frame = 0;
    };

    /** @brief Return the bytes of the values, or zero if the numbers make no sense. */
    [[nodiscard]] u64 get_light_probes_size(const Vec3u& counts, Span<const u8> groups) noexcept;

    /** @brief Baked light on the GPU as it was cooked, with the groups apart. */
    class LightProbeAssets {
    public:
        LightProbeAssets(Allocator& allocator, rhi::Device& device, rhi::Uploader& uploader) noexcept
            : m_allocator(allocator),
              m_device(device),
              m_uploader(uploader),
              m_probes(allocator),
              m_uploads(allocator) {}

        Status initialize(const RendererSettings& settings) noexcept;
        void shutdown() noexcept;

        [[nodiscard]] Result<Handle<LightProbes>> create(const LightProbesData& data) noexcept;
        void destroy(Handle<LightProbes> probes) noexcept;

        /** @brief Return null if there are too many. */
        [[nodiscard]] Handle<LightProbes> reserve() noexcept;
        void free(Handle<LightProbes> probes) noexcept { m_probes.destroy(probes); }

        /** @brief Copy the values to staging memory if there is room. Any thread. */
        void prepare(Handle<LightProbes> probes, Span<const byte> values) noexcept;

        /** @brief Start or continue the upload. Call it again in later frames until it returns true. */
        [[nodiscard]] Result<bool> load(Handle<LightProbes> probes, const LightProbesData& data) noexcept;

        /** @brief Remove the values and stop the upload. */
        void clear(Handle<LightProbes> probes) noexcept;

        /** @brief Return null for an asset that does not exist or is not loaded. */
        [[nodiscard]] LightProbesRecord* find_loaded(Handle<LightProbes> probes) noexcept;
        [[nodiscard]] u64 get_memory_size(Handle<LightProbes> probes) const noexcept;

        /** @brief Collect finished uploads. */
        void update() noexcept;

    private:
        Allocator&                                  m_allocator;
        rhi::Device&                                m_device;
        rhi::Uploader&                              m_uploader;
        rhi::CompletionQueue                        m_completions;
        BoundedPool<LightProbesRecord, LightProbes> m_probes;
        BoundedPool<ProbeUpload>                    m_uploads;
        bool                                        m_is_available = false;
    };

    /** @brief Loads `LightProbes` assets. */
    class LightProbesLoader final : public asset::AssetLoader {
    public:
        explicit LightProbesLoader(LightProbeAssets& assets) noexcept
            : m_assets(assets) {}

        [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
        [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
        void trim(asset::RawHandle handle, u32 level) noexcept override;
        void unload(asset::RawHandle handle) noexcept override;
        void free_slot(asset::RawHandle handle) noexcept override;

    private:
        LightProbeAssets& m_assets;
    };

} // namespace wmoge::render::detail
