// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "draw_groups_internal.hpp"
#include "handle_table_internal.hpp"
#include "scene_lights_internal.hpp"
#include "scene_objects_internal.hpp"
#include "scene_probes_internal.hpp"
#include "sky_light_internal.hpp"
#include "slot_allocator_internal.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/render/render_scene.hpp>

namespace wmoge::render::detail {

    class RenderSystemState;

    /** @brief Data of an instance that only the CPU needs. */
    struct InstanceRecord {
        Handle<Mesh> mesh;
        u32          draw_set       = DrawGroups::NO_SET; ///< NO_SET for a free entry.
        u32          slot_count     = 0;
        bool         is_waiting     = false;    ///< Changed since its last upload.
        bool         is_uploaded    = false;    ///< Can be drawn.
        bool         has_new_shadow = false;    ///< The next upload changes shadows.
        u32          transparent    = NO_ENTRY; ///< Place in the list of transparent instances.

        static constexpr u32 NO_ENTRY = 0xFFFF'FFFF;
    };

    /** @brief Contents of one RenderScene. */
    class SceneState {
    public:
        SceneState(Allocator& allocator, RenderSystemState& system) noexcept;
        ~SceneState();

        SceneState(const SceneState&)            = delete;
        SceneState& operator=(const SceneState&) = delete;

        Status initialize() noexcept;

        [[nodiscard]] SceneHandles& get_handles() noexcept { return m_handles; }
        [[nodiscard]] PageAllocator& get_packet_pages() const noexcept;

        void set_sun(const DirectionalLight& sun) noexcept { m_sun = sun; }
        void set_environment(const Environment& environment) noexcept { m_environment = environment; }

        void set_light_groups(const LightGroups& groups) noexcept { m_light_groups = groups; }

        /** @brief Remove an object of an earlier packet. Others stay unchanged. */
        void remove_instance(InstanceHandle handle) noexcept;

        /** @brief Remove an object added by the current packet, or end a handle without an object. */
        void remove_new_instance(InstanceHandle handle) noexcept;
        void add_instance(const InstanceAdd& instance) noexcept;
        void set_custom(const CustomChange& change) noexcept;
        void set_flags(const FlagsChange& change) noexcept;
        void set_parameter(const MaterialParameterChange& change) noexcept;
        void set_texture(const MaterialTextureChange& change) noexcept;

        /** @brief Move an instance. New ones have no earlier position. */
        void set_transform(const TransformChange& change) noexcept;

        /** @brief Add the passes that bring the GPU up to date. */
        void upload(rdg::RenderGraph& graph) noexcept;

        [[nodiscard]] bool is_alive(InstanceHandle handle) const noexcept;
        [[nodiscard]] Span<const Sphere> get_spheres() const noexcept {
            return m_spheres.as_span().first(m_index_count);
        }

        [[nodiscard]] const InstanceRecord& get_record(u32 index) const noexcept { return m_records[index]; }
        [[nodiscard]] const shaders::scene::Instance& get_instance(u32 index) const noexcept {
            return m_instances[index];
        }

        [[nodiscard]] u32 get_slot(u32 entry) noexcept { return m_slots[entry]; }

        /** @brief Return the indices of the material instances, one per slot of the mesh. */
        [[nodiscard]] Span<const u32> get_material_slots(u32 index) const noexcept {
            return m_slots.get(m_instances[index].first_slot, m_records[index].slot_count);
        }

        /** @brief Instances with any transparent part. */
        [[nodiscard]] Span<const u32> get_transparent_instances() const noexcept { return m_transparent.as_span(); }

        [[nodiscard]] SceneLights& get_lights() noexcept { return m_lights; }
        [[nodiscard]] const SceneLights& get_lights() const noexcept { return m_lights; }
        [[nodiscard]] SceneObjects<DecalInstanceDesc>& get_decals() noexcept { return m_decals; }
        [[nodiscard]] const SceneObjects<DecalInstanceDesc>& get_decals() const noexcept { return m_decals; }

        /** @brief Return a decal with its transform in the world, also if it follows a target. */
        [[nodiscard]] DecalInstanceDesc get_placed_decal(const DecalInstanceDesc& desc) const noexcept;
        [[nodiscard]] SceneObjects<FakeLightDesc>& get_fake_lights() noexcept { return m_fake_lights; }
        [[nodiscard]] const SceneObjects<FakeLightDesc>& get_fake_lights() const noexcept { return m_fake_lights; }
        [[nodiscard]] SceneObjects<FlareDesc>& get_flares() noexcept { return m_flares; }
        [[nodiscard]] const SceneObjects<FlareDesc>& get_flares() const noexcept { return m_flares; }
        [[nodiscard]] SceneVolumes& get_volumes() noexcept { return m_volumes; }
        [[nodiscard]] const SceneVolumes& get_volumes() const noexcept { return m_volumes; }
        [[nodiscard]] SceneReflections& get_reflections() noexcept { return m_reflections; }
        [[nodiscard]] const SceneReflections& get_reflections() const noexcept { return m_reflections; }
        [[nodiscard]] SceneObjects<FogVolumeDesc>& get_fog_volumes() noexcept { return m_fog_volumes; }
        [[nodiscard]] const SceneObjects<FogVolumeDesc>& get_fog_volumes() const noexcept { return m_fog_volumes; }
        [[nodiscard]] DrawGroups& get_groups() noexcept { return m_groups; }
        [[nodiscard]] const DirectionalLight& get_sun() const noexcept { return m_sun; }
        [[nodiscard]] const Environment& get_environment() const noexcept { return m_environment; }
        [[nodiscard]] const LightGroups& get_light_groups() const noexcept { return m_light_groups; }
        [[nodiscard]] const SkyLight& get_sky_light() const noexcept { return m_sky.get_light(); }

        /** @brief Return how many meters the wind has moved the clouds until now. */
        [[nodiscard]] Vec2 move_clouds(f64 time) noexcept;
        [[nodiscard]] const PersistentBuffer& get_instance_buffer() const noexcept { return m_instance_buffer; }
        [[nodiscard]] const PersistentBuffer& get_slot_buffer() const noexcept { return m_slot_buffer; }
        [[nodiscard]] SceneStats get_stats() const noexcept;

#if WG_ENABLE_NON_RETAIL
        debug_draw::DebugDraw debug_shapes; ///< Drawn by the renderer itself.
        bool                  has_debug_shapes = false;
#endif

    private:
        void clear_instance(u32 index) noexcept;
        void mark_waiting(u32 index) noexcept;
        void update_sphere(u32 index) noexcept;

        /** @brief Draw an instance with other pipelines after the sign of its scale has changed. */
        void change_mirroring(u32 index) noexcept;

        /** @brief Report that an object with these flags looks different inside the bounds. */
        void change_shadow(const Sphere& bounds, u32 flags) noexcept;

        void upload_removals(rdg::RenderGraph& graph) noexcept;
        void upload_transforms(rdg::RenderGraph& graph) noexcept;
        void upload_instances(rdg::RenderGraph& graph) noexcept;

    private:
        RenderSystemState& m_system;
        SceneHandles       m_handles;
        DrawGroups         m_groups;
        SceneLights        m_lights;

        SceneObjects<DecalInstanceDesc> m_decals;
        SceneObjects<FakeLightDesc>     m_fake_lights;
        SceneObjects<FlareDesc>         m_flares;
        SceneVolumes                    m_volumes;
        SceneReflections                m_reflections;
        SceneObjects<FogVolumeDesc>     m_fog_volumes;

        // Entries are selected by the index of the handle.
        Array<shaders::scene::Instance> m_instances; ///< Copy of the table on the GPU.
        Array<InstanceRecord>           m_records;
        Array<Sphere>                   m_spheres; ///< World bounds, kept together for fast tests.
        SlotAllocator                   m_slots;
        u32                             m_index_count    = 0; ///< One more than the highest index used so far.
        u32                             m_instance_count = 0;

        Array<u32>       m_transparent;
        Array<u32>       m_waiting; ///< Instances to upload as a whole, in the order of their change.
        Array<u32>       m_removed; ///< Entries freed by this packet.
        Array<u32>       m_moved;   ///< Instances whose transform changed in this packet.
        PersistentBuffer m_instance_buffer;
        PersistentBuffer m_slot_buffer;
        DirectionalLight m_sun;
        Environment      m_environment;
        LightGroups      m_light_groups;
        SkyModel         m_sky;
#if WG_ENABLE_NON_RETAIL
        bool m_has_moved_static = false; ///< The warning is in the log.
#endif
        Vec2 m_cloud_offset;
        f64  m_cloud_time     = 0.0; ///< Of the last movement in seconds.
        u64  m_uploaded_bytes = 0;
    };

} // namespace wmoge::render::detail
