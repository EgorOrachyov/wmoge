// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "scene_state_internal.hpp"

#include <wmoge/core/profile.hpp>

namespace wmoge::render {

    RenderScene::RenderScene(detail::SceneState& state) noexcept
        : m_state(state) {}

    void RenderScene::initialize() noexcept {
        for (u32 i = 0; i < 2; ++i) {
            m_packets[i].initialize(m_state.get_packet_memory(i), m_state.get_handles());
            m_packets[i].clear();
        }

        get_read_packet().m_is_applied = true;
    }

    void RenderScene::swap_packets() noexcept {
        WG_VERIFY(get_read_packet().m_is_applied, "Apply every packet, even if nothing is drawn");
        m_write_index = 1 - m_write_index;
        get_write_packet().clear();
    }

    Status RenderScene::apply(FramePacket& packet, rdg::RenderGraph& graph) noexcept {
        WG_PROFILE_SCOPE("RenderScene::apply");
        WG_VERIFY(!packet.m_is_applied, "Apply each packet once");
        packet.m_is_applied = true;
        if (packet.m_sun) {
            m_state.set_sun(*packet.m_sun);
        }

        if (packet.m_environment) {
            m_state.set_environment(*packet.m_environment);
        }

        const auto for_each_change = [&](auto list, auto&& visit) {
            for (const PacketWriter& writer : packet.m_writers) {
                (writer.*list).for_each(visit);
            }
        };

        for_each_change(&PacketWriter::m_removed, [&](const auto& change) { m_state.remove_instance(change); });
        for_each_change(&PacketWriter::m_added, [&](const auto& change) { m_state.add_instance(change); });
        for_each_change(&PacketWriter::m_transforms, [&](const auto& change) { m_state.set_transform(change); });
        for_each_change(&PacketWriter::m_customs, [&](const auto& change) { m_state.set_custom(change); });
        for_each_change(&PacketWriter::m_flags, [&](const auto& change) { m_state.set_flags(change); });

        for_each_change(&PacketWriter::m_removed_lights, [&](const auto& change) { m_state.remove_light(change); });
        for_each_change(&PacketWriter::m_lights, [&](const auto& change) { m_state.set_light(change); });

        // Objects added and removed in the same packet did not exist before.
        for_each_change(&PacketWriter::m_removed, [&](const auto& change) { m_state.remove_new_instance(change); });
        for_each_change(&PacketWriter::m_removed_lights, [&](const auto& change) { m_state.remove_new_light(change); });
        for_each_change(&PacketWriter::m_parameters, [&](const auto& change) { m_state.set_parameter(change); });
        for_each_change(&PacketWriter::m_textures, [&](const auto& change) { m_state.set_texture(change); });
        m_state.upload(graph);
        return StatusCode::Ok;
    }

    SceneStats RenderScene::get_stats() const noexcept {
        return m_state.get_stats();
    }

} // namespace wmoge::render
