// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "../system_state_internal.hpp"
#include "scene_state_internal.hpp"

#include <wmoge/core/try.hpp>

#include <algorithm>
#include <cstddef>

namespace wmoge::render::detail {

    namespace {

        using GpuInstance = shaders::scene::Instance;

        constexpr u32 DEFORMATION_SHIFT   = 8;
        constexpr u32 VERTEX_FORMAT_SHIFT = 12;
        constexpr u32 MIRRORED_BIT        = 1 << 16; ///< Also in scene.hlsl.
        constexpr u32 LIGHT_GROUP_SHIFT   = 17;
        constexpr u32 FLAGS_MASK          = 0xFF;
        constexpr u32 STATIC_BIT          = static_cast<u32>(InstanceFlag::Static);
        constexpr u32 SHADOW_BITS =
            static_cast<u32>(InstanceFlag::Visible) | static_cast<u32>(InstanceFlag::CastShadow);

        // The update shader writes the frame of the last move behind both transforms and the custom value.
        static_assert(sizeof(GpuInstance) == 144 && offsetof(GpuInstance, moved_frame) == 128);

        [[nodiscard]] bool is_mirrored(const Affine3& transform) noexcept {
            return math::determinant(transform) < 0.0f;
        }

    } // namespace

    SceneState::SceneState(Allocator& allocator, RenderSystemState& system) noexcept
        :
#if WG_ENABLE_NON_RETAIL
          debug_shapes(allocator),
#endif
          m_system(system),
          m_handles(allocator),
          m_groups(allocator, system.geometry, system.materials),
          m_lights(allocator),
          m_decals(allocator),
          m_fake_lights(allocator),
          m_flares(allocator),
          m_volumes(allocator, system),
          m_reflections(allocator, system),
          m_fog_volumes(allocator),
          m_instances(allocator),
          m_records(allocator),
          m_spheres(allocator),
          m_slots(allocator),
          m_transparent(allocator),
          m_waiting(allocator),
          m_removed(allocator),
          m_moved(allocator) {
    }

    SceneState::~SceneState() {
        for (u32 i = 0; i < m_index_count; ++i) {
            if (m_records[i].draw_set != DrawGroups::NO_SET) {
                clear_instance(i);
            }
        }

        m_lights.destroy(m_system.device);
        m_volumes.destroy();
        m_reflections.destroy();
        m_groups.destroy_buffers(m_system.device);
        m_instance_buffer.destroy(m_system.device);
        m_slot_buffer.destroy(m_system.device);
    }

    Status SceneState::initialize() noexcept {
        const RendererSettings& settings = m_system.settings;
        const u32               count    = settings.max_instances;
        WG_TRY(m_handles.instances.initialize(count));
        WG_TRY(m_handles.lights.initialize(settings.max_lights));
        WG_TRY(m_lights.initialize(settings));
        WG_TRY(m_handles.decals.initialize(settings.max_decals));
        WG_TRY(m_decals.initialize(settings.max_decals));
        WG_TRY(m_handles.fake_lights.initialize(settings.max_fake_lights));
        WG_TRY(m_fake_lights.initialize(settings.max_fake_lights));
        WG_TRY(m_handles.flares.initialize(settings.max_flares));
        WG_TRY(m_flares.initialize(settings.max_flares));
        WG_TRY(m_handles.probe_volumes.initialize(settings.max_probe_volumes));
        WG_TRY(m_volumes.initialize(settings));
        WG_TRY(m_handles.reflection_probes.initialize(settings.max_reflection_probes));
        WG_TRY(m_reflections.initialize(settings));
        WG_TRY(m_handles.fog_volumes.initialize(settings.max_fog_volumes));
        WG_TRY(m_fog_volumes.initialize(settings.max_fog_volumes));
        WG_TRY(m_groups.initialize(m_system.device, settings));
        WG_TRY(m_instances.try_reserve(count, WG_ALLOC_META("render instances")));
        WG_TRY(m_records.try_reserve(count, WG_ALLOC_META("render instances")));
        WG_TRY(m_spheres.try_reserve(count, WG_ALLOC_META("render instances")));
        WG_TRY(m_transparent.try_reserve(count, WG_ALLOC_META("render instances")));
        WG_TRY(m_waiting.try_reserve(count, WG_ALLOC_META("render instances")));
        WG_TRY(m_removed.try_reserve(count, WG_ALLOC_META("render instances")));
        WG_TRY(m_moved.try_reserve(count, WG_ALLOC_META("render instances")));
        m_instances.resize(count);
        m_records.resize(count);
        m_spheres.resize(count);

        // Most instances have one or two slots.
        const u32 slot_count = count * 2 + (1u << (SlotAllocator::CLASS_COUNT - 1));
        WG_TRY(m_slots.initialize(slot_count));

        WG_TRY(m_instance_buffer.create(m_system.device, "instances", u64{count} * sizeof(GpuInstance)));
        return m_slot_buffer.create(m_system.device, "material slots", u64{slot_count} * sizeof(u32));
    }

    PageAllocator& SceneState::get_packet_pages() const noexcept {
        return m_system.packet_pages;
    }

    DecalInstanceDesc SceneState::get_placed_decal(const DecalInstanceDesc& desc) const noexcept {
        DecalInstanceDesc result = desc;
        if (desc.target && is_alive(desc.target)) {
            result.transform = m_instances[get_index(desc.target)].world_from_local * desc.transform;
        }

        return result;
    }

    bool SceneState::is_alive(InstanceHandle handle) const noexcept {
        return m_records[get_index(handle)].draw_set != DrawGroups::NO_SET;
    }

    void SceneState::remove_instance(InstanceHandle handle) noexcept {
        if (is_alive(handle)) {
            clear_instance(get_index(handle));
            m_removed.push_back(get_index(handle));
            m_handles.instances.release(handle);
        }
    }

    void SceneState::remove_new_instance(InstanceHandle handle) noexcept {
        if (m_handles.instances.is_valid(handle)) {
            remove_instance(handle);
        }

        if (m_handles.instances.is_valid(handle)) {
            m_handles.instances.release(handle);
        }
    }

    void SceneState::clear_instance(u32 index) noexcept {
        InstanceRecord& record   = m_records[index];
        GpuInstance&    instance = m_instances[index];
        for (u32 i = 0; i < record.slot_count; ++i) {
            m_system.materials.remove_user(m_slots[instance.first_slot + i]);
        }

        if (record.transparent != InstanceRecord::NO_ENTRY) {
            const u32 last                    = m_transparent.back();
            m_transparent[record.transparent] = last;
            m_records[last].transparent       = record.transparent;
            m_transparent.pop_back();
        }

        if (record.is_uploaded) {
            change_shadow(m_spheres[index], instance.flags);
        }

        m_slots.free(instance.first_slot, record.slot_count);
        m_groups.release(record.draw_set);
        --m_system.geometry.get(record.mesh).instance_count;
        --m_instance_count;

        // The entry stays in the list of waiting ones if it is there.
        const bool is_waiting = record.is_waiting;
        instance              = {};
        record                = {};
        record.is_waiting     = is_waiting;
    }

    void SceneState::add_instance(const InstanceAdd& add) noexcept {
        const u32 index = get_index(add.handle);
        m_index_count   = std::max(m_index_count, index + 1);

        // Assets can contain this error, so it must not end the game.
        MeshRecord& mesh = m_system.geometry.get(add.mesh);
        if (add.material_count != mesh.slot_count) {
            WG_LOG_ERROR(
                LOG_RENDER,
                "An object has {} materials, but its mesh has {} slots. It is not drawn",
                add.material_count,
                mesh.slot_count
            );
            return;
        }

        // The handle stays valid without an object if a limit is reached, so later changes are harmless.
        const u32 first_slot = m_slots.allocate(add.material_count);
        if (first_slot == SlotAllocator::NO_BLOCK) {
            WG_LOG_ERROR(LOG_RENDER, "Too many material slots. Raise render.max_instances");
            return;
        }

        const Span<const Handle<MaterialInstance>>        materials(add.materials, add.material_count);
        const bool                                        has_mirror = is_mirrored(add.transform);
        FixedArray<Handle<Material>, MeshData::MAX_SLOTS> parents;
        for (const Handle<MaterialInstance> material : materials) {
            parents.push_back(m_system.materials.get(material).material);
        }

        const auto set = m_groups.acquire(add.mesh, add.deformation, has_mirror, parents);
        if (!set) {
            m_slots.free(first_slot, add.material_count);
            return;
        }

        for (u32 i = 0; i < add.material_count; ++i) {
            m_slots[first_slot + i] = get_index(materials[i]);
            m_system.materials.add_user(materials[i]);
        }

        ++mesh.instance_count;
        ++m_instance_count;
        InstanceRecord& record = m_records[index];
        record.mesh            = add.mesh;
        record.draw_set        = set.value();
        record.slot_count      = add.material_count;
        record.is_uploaded     = false;
        record.has_new_shadow  = true;
        if (m_groups.get_set(set.value()).has_transparent) {
            record.transparent = static_cast<u32>(m_transparent.size());
            m_transparent.push_back(index);
        }

        m_instances[index] = {
            .world_from_local          = add.transform,
            .previous_world_from_local = add.transform,
            .custom                    = add.custom,
            .mesh                      = get_index(add.mesh),
            .draw_set                  = set.value(),
            .first_slot                = first_slot,
            .flags         = u32{add.flags.bits()} | (static_cast<u32>(add.deformation) << DEFORMATION_SHIFT)
                             | (static_cast<u32>(mesh.format) << VERTEX_FORMAT_SHIFT) | (has_mirror ? MIRRORED_BIT : 0)
                             | (u32{add.light_group} << LIGHT_GROUP_SHIFT),
            .sort_priority = add.sort_priority,
        };
        update_sphere(index);
        mark_waiting(index);
    }

    void SceneState::set_custom(const CustomChange& change) noexcept {
        if (is_alive(change.handle)) {
            const u32 index           = get_index(change.handle);
            m_instances[index].custom = change.custom;
            mark_waiting(index);
        }
    }

    void SceneState::set_flags(const FlagsChange& change) noexcept {
        if (is_alive(change.handle)) {
            const u32 index = get_index(change.handle);
            u32&      flags = m_instances[index].flags;
            const u32 old   = flags;
            flags           = (flags & ~FLAGS_MASK) | change.flags.bits();
            mark_waiting(index);
            if (((flags ^ old) & (SHADOW_BITS | STATIC_BIT)) != 0) {
                // The old shadow ends when the new flags are uploaded, usually in this frame.
                change_shadow(m_spheres[index], old);
                m_records[index].has_new_shadow = true;
            }
        }
    }

    void SceneState::set_transform(const TransformChange& change) noexcept {
        if (!is_alive(change.handle)) {
            return;
        }

        const u32    index    = get_index(change.handle);
        const Sphere old      = m_spheres[index];
        GpuInstance& instance = m_instances[index];
        if (instance.world_from_local == change.transform) {
            return;
        }

#if WG_ENABLE_NON_RETAIL
        if ((instance.flags & STATIC_BIT) != 0 && !m_has_moved_static) {
            m_has_moved_static = true;
            WG_LOG_WARNING(
                LOG_RENDER,
                "A static object has moved to {} {} {}, which draws the shadows around it again. This is logged once",
                change.transform.get_translation().x,
                change.transform.get_translation().y,
                change.transform.get_translation().z
            );
        }
#endif

        const bool is_first = instance.moved_frame != m_system.frame;
        WG_ASSERT(is_first, "An instance moved twice in one packet");

        // A new object has no earlier position.
        const bool is_uploaded = m_records[index].is_uploaded;
        if (!is_uploaded) {
            instance.previous_world_from_local = change.transform;
        } else if (is_first) {
            instance.previous_world_from_local = instance.world_from_local;
            m_moved.push_back(index);
        }

        instance.world_from_local = change.transform;
        instance.moved_frame      = m_system.frame;
        update_sphere(index);
        if (is_mirrored(change.transform) != ((instance.flags & MIRRORED_BIT) != 0)) {
            change_mirroring(index);
        }

        if (is_uploaded) {
            change_shadow(old, instance.flags);
            change_shadow(m_spheres[index], instance.flags);
        }
    }

    void SceneState::change_mirroring(u32 index) noexcept {
        InstanceRecord& record   = m_records[index];
        GpuInstance&    instance = m_instances[index];

        FixedArray<Handle<Material>, MeshData::MAX_SLOTS> materials;
        for (const u32 material : get_material_slots(index)) {
            materials.push_back(m_system.materials.get_material(material));
        }

        const auto deformation = static_cast<Deformation>((instance.flags >> DEFORMATION_SHIFT) & 0xF);
        const bool has_mirror  = (instance.flags & MIRRORED_BIT) == 0;
        const auto set         = m_groups.acquire(record.mesh, deformation, has_mirror, materials);
        if (!set) {
            return; // The log names the limit. Until then, its back faces are visible.
        }

        m_groups.release(record.draw_set);
        record.draw_set   = set.value();
        instance.draw_set = set.value();
        instance.flags ^= MIRRORED_BIT;
        mark_waiting(index);

        // Another mesh can take over the old set, so the instance stays hidden until its new one arrives.
        if (record.is_uploaded) {
            record.is_uploaded    = false;
            record.has_new_shadow = true;
            m_removed.push_back(index);
        }
    }

    void SceneState::change_shadow(const Sphere& bounds, u32 flags) noexcept {
        if ((flags & SHADOW_BITS) == SHADOW_BITS) {
            m_lights.change_object(bounds, (flags & STATIC_BIT) != 0);
        }
    }

    void SceneState::set_parameter(const MaterialParameterChange& change) noexcept {
        // The instance can be gone since the packet was filled.
        Materials& materials = m_system.materials;
        if (materials.is_valid(change.material)
            && !materials.set_parameter(change.material, change.name, change.value)) {
            WG_LOG_WARNING(LOG_RENDER, "A packet changes an unknown material parameter");
        }
    }

    void SceneState::set_texture(const MaterialTextureChange& change) noexcept {
        Materials& materials = m_system.materials;
        if (materials.is_valid(change.material)
            && !materials.set_texture(change.material, change.name, change.texture)) {
            WG_LOG_WARNING(LOG_RENDER, "A packet changes an unknown texture slot of a material");
        }
    }

    void SceneState::update_sphere(u32 index) noexcept {
        const MeshRecord& mesh = m_system.geometry.get(m_records[index].mesh);
        m_spheres[index]       = math::transform_sphere(m_instances[index].world_from_local, mesh.sphere);
    }

    void SceneState::mark_waiting(u32 index) noexcept {
        if (!m_records[index].is_waiting) {
            m_records[index].is_waiting = true;
            m_waiting.push_back(index);
        }
    }

    void SceneState::upload(rdg::RenderGraph& graph) noexcept {
        m_instance_buffer.import(graph, "instances");
        m_slot_buffer.import(graph, "material slots");
        m_uploaded_bytes = m_system.materials.upload(graph, m_system.pipelines.upload, m_system.textures);

        const auto to_light = [](const Color& color, f32 scale) { return Vec3(color.r, color.g, color.b) * scale; };
        GroupLight light;
        for (u32 i = 0; i < LightGroups::LAMP_COUNT; ++i) {
            light[i] = to_light(m_light_groups.colors[i], 1.0f);
        }

        m_sky.update(m_environment, m_sun);
        light.back() = m_sky.get_light().ambient_above;
        m_volumes.update(graph, light);
        m_reflections.update(graph);

        // Whole instances follow the transforms, because they contain the same new values.
        upload_removals(graph);
        upload_transforms(graph);

        // New instances must find their groups.
        if (const Optional<u64> bytes = m_groups.upload(graph, m_system.pipelines.upload)) {
            m_uploaded_bytes += *bytes;
            m_system.upload_budget -= std::min(*bytes, m_system.upload_budget);
            upload_instances(graph);
        }
    }

    Vec2 SceneState::move_clouds(f64 time) noexcept {
        // Several views may ask in the same frame. After a pause, clouds do not jump.
        const WindSettings& wind  = m_environment.wind;
        const f32           delta = static_cast<f32>(std::clamp(time - m_cloud_time, 0.0, 0.1));
        m_cloud_time              = time;
        m_cloud_offset -= Vec2(wind.direction.x, wind.direction.z) * (wind.speed * delta);
        return m_cloud_offset;
    }

    void SceneState::upload_removals(rdg::RenderGraph& graph) noexcept {
        if (m_removed.empty()) {
            return;
        }

        // Without flags, an entry is invisible. This never waits for the budget.
        RecordUpload records;
        if (!records.initialize(m_system.device, static_cast<u32>(m_removed.size()), sizeof(u32))) {
            for (const u32 index : m_removed) {
                mark_waiting(index);
            }
        } else {
            for (const u32 index : m_removed) {
                records.add(index, u32{0});
            }

            records.add_copy_pass(
                graph,
                "remove instances",
                m_system.pipelines.upload,
                {.buffer = m_instance_buffer, .stride = sizeof(GpuInstance), .offset = offsetof(GpuInstance, flags)}
            );
            m_uploaded_bytes += records.get_size();
        }

        m_removed.clear();
    }

    void SceneState::upload_transforms(rdg::RenderGraph& graph) noexcept {
        if (m_moved.empty()) {
            return;
        }

        RecordUpload records;
        if (!records.initialize(m_system.device, static_cast<u32>(m_moved.size()), sizeof(Affine3))) {
            for (const u32 index : m_moved) {
                mark_waiting(index);
            }
        } else {
            for (const u32 index : m_moved) {
                records.add(index, m_instances[index].world_from_local);
            }

            records.add_transform_pass(
                graph,
                m_system.pipelines.upload,
                {.buffer = m_instance_buffer, .stride = sizeof(GpuInstance)},
                m_system.frame
            );
            m_uploaded_bytes += records.get_size();
        }

        m_moved.clear();
    }

    void SceneState::upload_instances(rdg::RenderGraph& graph) noexcept {
        constexpr u64 INSTANCE_BYTES = sizeof(GpuInstance) + sizeof(u32);
        constexpr u64 SLOT_BYTES     = 2 * sizeof(u32);

        u32 count      = 0;
        u32 slot_count = 0;
        u64 bytes      = 0;
        while (count < m_waiting.size()) {
            const u32 slots = m_records[m_waiting[count]].slot_count;
            const u64 size  = INSTANCE_BYTES + slots * SLOT_BYTES;
            if (bytes + size > m_system.upload_budget) {
                break;
            }

            bytes += size;
            slot_count += slots;
            ++count;
        }

        if (count == 0) {
            return;
        }

        RecordUpload instances;
        RecordUpload slots;
        if (!instances.initialize(m_system.device, count, sizeof(GpuInstance))
            || (slot_count > 0 && !slots.initialize(m_system.device, slot_count, sizeof(u32)))) {
            return; // The frame memory is full. Try again in the next frame.
        }

        for (const u32 index : m_waiting.as_span().first(count)) {
            InstanceRecord&    record   = m_records[index];
            const GpuInstance& instance = m_instances[index];
            instances.add(index, instance);
            for (u32 i = 0; i < record.slot_count; ++i) {
                slots.add(instance.first_slot + i, m_slots[instance.first_slot + i]);
            }

            record.is_waiting  = false;
            record.is_uploaded = true;
            if (record.has_new_shadow) {
                record.has_new_shadow = false;
                change_shadow(m_spheres[index], instance.flags);
            }
        }

        std::move(m_waiting.begin() + count, m_waiting.end(), m_waiting.begin());
        m_waiting.resize(m_waiting.size() - count);

        const UploadPipelines& pipelines = m_system.pipelines.upload;
        instances.add_copy_pass(
            graph,
            "upload instances",
            pipelines,
            {.buffer = m_instance_buffer, .stride = sizeof(GpuInstance)}
        );
        if (slot_count > 0) {
            slots.add_copy_pass(
                graph,
                "upload material slots",
                pipelines,
                {.buffer = m_slot_buffer, .stride = sizeof(u32)}
            );
        }

        m_system.upload_budget -= bytes;
        m_uploaded_bytes += bytes;
    }

    SceneStats SceneState::get_stats() const noexcept {
        return {
            .instance_count         = m_instance_count,
            .light_count            = m_lights.get_count(),
            .fake_light_count       = m_fake_lights.get_count(),
            .decal_count            = m_decals.get_count(),
            .flare_count            = m_flares.get_count(),
            .probe_volume_count     = m_volumes.get_count(),
            .reflection_probe_count = m_reflections.get_count(),
            .fog_volume_count       = m_fog_volumes.get_count(),
            .updated_volume_count   = m_volumes.get_update_count(),
            .waiting_count          = static_cast<u32>(m_waiting.size()),
            .draw_set_count         = m_groups.get_set_count(),
            .draw_group_count       = m_groups.get_group_count(),
            .uploaded_bytes         = m_uploaded_bytes,
        };
    }

} // namespace wmoge::render::detail
