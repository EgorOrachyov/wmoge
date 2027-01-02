// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/frame_packet.hpp>

namespace wmoge::render {

    namespace detail {

        class RenderSystemState;
        class SceneState;

    } // namespace detail

    struct SceneStats {
        u32 instance_count         = 0;
        u32 light_count            = 0; ///< Without the sun.
        u32 fake_light_count       = 0;
        u32 decal_count            = 0;
        u32 flare_count            = 0;
        u32 probe_volume_count     = 0;
        u32 reflection_probe_count = 0;
        u32 fog_volume_count       = 0;
        u32 updated_volume_count   = 0; ///< Volumes whose light the last packet changed.
        u32 waiting_count          = 0; ///< Instances that wait for the upload budget.
        u32 draw_set_count         = 0;
        u32 draw_group_count       = 0;
        u64 uploaded_bytes         = 0; ///< By the last packet.
    };

    /**
     * @brief Everything placed in one world. RenderSystem creates it.
     *
     * Objects change only through packets, so simulation can fill one packet while rendering uses the scene.
     */
    class RenderScene {
    public:
        WG_ENGINE_API explicit RenderScene(detail::SceneState& state) noexcept;

        RenderScene(const RenderScene&)            = delete;
        RenderScene& operator=(const RenderScene&) = delete;

        /** @brief Packet to fill. Each call of swap_packets selects the other one. */
        [[nodiscard]] FramePacket& get_write_packet() noexcept { return m_packets[m_write_index]; }

        /** @brief Packet to draw. */
        [[nodiscard]] FramePacket& get_read_packet() noexcept { return m_packets[1 - m_write_index]; }

        /** @brief Exchange both packets between frames and empty the new one to fill. The last one must be applied. */
        WG_ENGINE_API void swap_packets() noexcept;

        /**
         * @brief Change the scene and add the passes that upload the changes. Call it once per frame after
         * RenderSystem::begin_frame, even if nothing is drawn.
         */
        WG_ENGINE_API Status apply(FramePacket& packet, rdg::RenderGraph& graph) noexcept;

        [[nodiscard]] WG_ENGINE_API SceneStats get_stats() const noexcept;
        [[nodiscard]] detail::SceneState& get_state() const noexcept { return m_state; }

    private:
        friend class RenderSystem;

        void initialize() noexcept;

    private:
        detail::SceneState& m_state;
        FramePacket         m_packets[2];
        u32                 m_write_index = 0;
    };

} // namespace wmoge::render
