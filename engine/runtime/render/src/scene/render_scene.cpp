// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_state_internal.hpp"

#include <wmoge/core/profile.hpp>

namespace wmoge::render {

    RenderScene::RenderScene(detail::SceneState& state) noexcept
        : m_state(state) {}

    void RenderScene::initialize() noexcept {
        for (u32 i = 0; i < 2; ++i) {
            m_packets[i].initialize(m_state.get_packet_pages(), m_state.get_handles());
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

        if (packet.m_light_groups) {
            m_state.set_light_groups(*packet.m_light_groups);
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

        const auto apply_objects =
            [&]<typename T, typename Desc>(detail::ObjectChanges<T, Desc> PacketWriter::* changes, auto& objects) {
                detail::HandleTable<T>& handles = m_state.get_handles().template get<T>();
                for (const PacketWriter& writer : packet.m_writers) {
                    (writer.*changes).removed.for_each([&](Handle<T> handle) {
                        if (objects.is_alive(detail::get_index(handle))) {
                            objects.remove(detail::get_index(handle));
                            handles.release(handle);
                        }
                    });
                }

                for (const PacketWriter& writer : packet.m_writers) {
                    (writer.*changes).changed.for_each([&](const auto& change) {
                        if (handles.is_valid(change.handle)) {
                            objects.set(detail::get_index(change.handle), change.desc);
                        }
                    });
                }

                // Objects added and removed in the same packet did not exist before.
                for (const PacketWriter& writer : packet.m_writers) {
                    (writer.*changes).removed.for_each([&](Handle<T> handle) {
                        if (handles.is_valid(handle)) {
                            if (objects.is_alive(detail::get_index(handle))) {
                                objects.remove(detail::get_index(handle));
                            }

                            handles.release(handle);
                        }
                    });
                }
            };
        apply_objects(&PacketWriter::m_lights, m_state.get_lights());
        apply_objects(&PacketWriter::m_decals, m_state.get_decals());
        apply_objects(&PacketWriter::m_fake_lights, m_state.get_fake_lights());
        apply_objects(&PacketWriter::m_flares, m_state.get_flares());
        apply_objects(&PacketWriter::m_probe_volumes, m_state.get_volumes());
        apply_objects(&PacketWriter::m_reflection_probes, m_state.get_reflections());
        apply_objects(&PacketWriter::m_fog_volumes, m_state.get_fog_volumes());

        // Objects added and removed in the same packet did not exist before.
        for_each_change(&PacketWriter::m_removed, [&](const auto& change) { m_state.remove_new_instance(change); });
        for_each_change(&PacketWriter::m_parameters, [&](const auto& change) { m_state.set_parameter(change); });
        for_each_change(&PacketWriter::m_textures, [&](const auto& change) { m_state.set_texture(change); });
        m_state.upload(graph);
        return StatusCode::Ok;
    }

    SceneStats RenderScene::get_stats() const noexcept {
        return m_state.get_stats();
    }

} // namespace wmoge::render
