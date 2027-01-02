// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "probe_atlas_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>
#include <wmoge/render/texture.generated.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/shader/pass.hpp>

namespace wmoge::render::detail {

    class RenderSystemState;

    /** @brief Current light of each group, multiplied with its baked light. The last one is the sky. */
    using GroupLight = std::array<Vec3, LightGroups::COUNT>;

    /** @brief Texture that keeps its contents between frames. Shaders read it between the passes that change it. */
    struct PersistentTexture {
        rhi::TextureHandle texture;
        rdg::TextureRef    ref; ///< In the graph of the current frame.
        bool               is_new = true;

        Status create(rhi::Device& device, const rhi::TextureDesc& desc) noexcept;
        void destroy(rhi::Device& device) noexcept;

        /** @brief Add the texture to a new graph. */
        void import(rdg::RenderGraph& graph, StringView name) noexcept;
    };

    struct ProbeVolumeRecord {
        ProbeVolumeDesc          desc;
        Optional<ProbePlacement> place; ///< Empty until the probes are loaded.
        Vec3u                    counts;
        GroupLight               light      = {};    ///< Shown by the atlas.
        bool                     is_alive   = false; ///< Applied and not removed.
        bool                     is_visible = false; ///< The atlas contains its light.
        bool                     has_failed = false; ///< The atlas had no space.
    };

    /** @brief Boxes with baked light. The atlas holds their light as the groups shine right now. */
    class SceneVolumes {
    public:
        static constexpr u32 MAX_UPDATES = 64; ///< In one frame. Others wait.

        SceneVolumes(Allocator& allocator, RenderSystemState& system) noexcept
            : m_system(system),
              m_volumes(allocator),
              m_atlas(allocator) {}

        Status initialize(const RendererSettings& settings) noexcept;
        void destroy() noexcept;

        void set(u32 volume, const ProbeVolumeDesc& desc) noexcept;
        void remove(u32 volume) noexcept;
        [[nodiscard]] bool is_alive(u32 volume) const noexcept { return m_volumes[volume].is_alive; }

        /** @brief Give new volumes a place and calculate the light of those whose groups have changed. */
        void update(rdg::RenderGraph& graph, const GroupLight& light) noexcept;

        /** @brief Entries selected by the index of the handle. Some are free. */
        [[nodiscard]] Span<const ProbeVolumeRecord> get_volumes() const noexcept {
            return m_volumes.as_span().first(m_index_count);
        }

        [[nodiscard]] u32 get_count() const noexcept { return m_count; }
        [[nodiscard]] u32 get_update_count() const noexcept { return static_cast<u32>(m_updates.size()); }
        [[nodiscard]] const ProbeAtlas& get_atlas() const noexcept { return m_atlas; }

        /** @brief Return the light of one color, or null without any loaded volume. */
        [[nodiscard]] rdg::TextureRef get_texture(u32 channel) const noexcept { return m_textures[channel].ref; }

    private:
        struct Update {
            shader::BufferRange params;
            rhi::BufferHandle   values;
            rdg::BufferRef      values_ref;
            Vec3u               counts;
        };

        void release(ProbeVolumeRecord& record) noexcept;
        [[nodiscard]] bool create_textures() noexcept;
        void add_update(rdg::RenderGraph& graph, ProbeVolumeRecord& record, const GroupLight& light) noexcept;

    private:
        RenderSystemState&              m_system;
        Array<ProbeVolumeRecord>        m_volumes;
        ProbeAtlas                      m_atlas;
        PersistentTexture               m_textures[3]; ///< Red, green and blue. Created with the first volume.
        FixedArray<Update, MAX_UPDATES> m_updates;
        u32                             m_first_update = 0; ///< Volume to look at first.
        u32                             m_index_count  = 0; ///< One more than the highest index used so far.
        u32                             m_count        = 0;
    };

    struct ReflectionProbeRecord {
        ReflectionProbeDesc desc;
        bool                is_alive   = false; ///< Applied and not removed.
        bool                is_visible = false; ///< The array contains its cubemap.
        bool                has_failed = false; ///< The cubemap has another size or format.
    };

    /** @brief Cubemaps of rooms. They share one array, in which each probe has a fixed place. */
    class SceneReflections {
    public:
        static constexpr u32           CUBE_SIZE      = 256;
        static constexpr u32           CUBE_MIP_COUNT = 7;
        static constexpr TextureFormat CUBE_FORMAT    = TextureFormat::Bc6h;
        static constexpr u32           MAX_COPIES     = 4; ///< In one frame. Others wait.

        SceneReflections(Allocator& allocator, RenderSystemState& system) noexcept
            : m_system(system),
              m_probes(allocator) {}

        Status initialize(const RendererSettings& settings) noexcept;
        void destroy() noexcept;

        void set(u32 probe, const ReflectionProbeDesc& desc) noexcept;
        void remove(u32 probe) noexcept;
        [[nodiscard]] bool is_alive(u32 probe) const noexcept { return m_probes[probe].is_alive; }

        /** @brief Copy the cubemaps of new probes when they are loaded. */
        void update(rdg::RenderGraph& graph) noexcept;

        /** @brief Entries selected by the index of the handle, which is also the place in the array. */
        [[nodiscard]] Span<const ReflectionProbeRecord> get_probes() const noexcept {
            return m_probes.as_span().first(m_index_count);
        }

        [[nodiscard]] u32 get_count() const noexcept { return m_count; }

        /** @brief Return the array of all cubemaps, or null before the first one is loaded. */
        [[nodiscard]] rdg::TextureRef get_texture() const noexcept { return m_cubemaps.ref; }

    private:
        void add_copy_pass(rdg::RenderGraph& graph, u32 probe, bool is_first) noexcept;

    private:
        RenderSystemState&           m_system;
        Array<ReflectionProbeRecord> m_probes;
        PersistentTexture            m_cubemaps;
        u32                          m_index_count = 0; ///< One more than the highest index used so far.
        u32                          m_count       = 0;
        bool                         m_has_failed  = false; ///< The array cannot be created.
    };

} // namespace wmoge::render::detail
