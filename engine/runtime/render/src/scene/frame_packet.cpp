// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "handle_table_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/render/frame_packet.hpp>

#include <cstring>

namespace wmoge::render {

    void* detail::PacketMemory::try_allocate(usize size, usize alignment) noexcept {
        // Reserving the worst case keeps the allocation a single atomic operation.
        const usize reserved  = size + alignment - 1;
        const usize page_size = m_pages->page_size();
        Page*       page      = m_page.load(std::memory_order_acquire);
        if (reserved <= page_size - sizeof(Page)) {
            while (page || (page = add_page(nullptr)) != nullptr) {
                const usize start = sizeof(Page) + page->used.fetch_add(reserved, std::memory_order_relaxed);
                if (start + reserved <= page_size) {
                    m_used.fetch_add(reserved, std::memory_order_relaxed);
                    byte* const memory  = reinterpret_cast<byte*>(page) + start;
                    const auto  address = reinterpret_cast<uptr>(memory);
                    return memory + (alignment - address % alignment) % alignment;
                }

                page = add_page(page);
                if (!page) {
                    break;
                }
            }
        }

        if (!m_is_full.exchange(true, std::memory_order_relaxed)) {
            WG_LOG_ERROR(LOG_RENDER, "A frame changes too much. Raise render.packet_memory_mb");
        }

        return nullptr;
    }

    detail::PacketMemory::Page* detail::PacketMemory::add_page(const Page* full) noexcept {
        const std::lock_guard lock(m_mutex);
        Page* const           newest = m_page.load(std::memory_order_relaxed);
        if (newest != full) {
            return newest; // Another thread was faster.
        }

        // The pool grows by single pages. Another packet can take the new one first.
        MemoryBlock block = m_pages->try_acquire();
        while (!block && m_pages->provision(1)) {
            block = m_pages->try_acquire();
        }

        if (!block) {
            return nullptr;
        }

        Page* const page = std::construct_at(reinterpret_cast<Page*>(block.data));
        page->next       = newest;
        m_page.store(page, std::memory_order_release);
        return page;
    }

    void detail::PacketMemory::clear() noexcept {
        for (Page* page = m_page.exchange(nullptr); page != nullptr;) {
            Page* const next = page->next;
            std::destroy_at(page);
            m_pages->release({reinterpret_cast<byte*>(page), m_pages->page_size()});
            page = next;
        }

        m_used.store(0, std::memory_order_relaxed);
        m_is_full.store(false, std::memory_order_relaxed);
    }

    template<typename T>
    Status PacketWriter::push(detail::PacketList<T>& list, const T& value) noexcept {
        WG_VERIFY(m_memory != nullptr, "Get writers only from packets of a scene");
        if (list.try_push(*m_memory, value) != nullptr) {
            return StatusCode::Ok;
        }

        return StatusCode::OutOfCapacity;
    }

    Result<InstanceHandle> PacketWriter::add_instance(const MeshInstanceDesc& desc) noexcept {
        WG_VERIFY(desc.mesh && !desc.materials.empty(), "An instance needs a mesh and materials");
        WG_VERIFY(desc.deformation == Deformation::Static, "Only static instances are implemented");
        WG_VERIFY(desc.light_group < LightGroups::LAMP_COUNT, "Unknown light group");

        const usize bytes     = desc.materials.size_bytes();
        void* const materials = m_memory->try_allocate(bytes, alignof(Handle<MaterialInstance>));
        if (materials == nullptr) {
            return StatusCode::OutOfCapacity;
        }

        std::memcpy(materials, desc.materials.data(), bytes);
        const InstanceHandle handle = m_handles->instances.reserve();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "The scene is full. Raise render.max_instances");
            return StatusCode::OutOfCapacity;
        }

        const Status status = push(
            m_added,
            {
                .handle         = handle,
                .mesh           = desc.mesh,
                .materials      = static_cast<const Handle<MaterialInstance>*>(materials),
                .material_count = static_cast<u32>(desc.materials.size()),
                .transform      = desc.transform,
                .custom         = desc.custom,
                .deformation    = desc.deformation,
                .sort_priority  = desc.sort_priority,
                .light_group    = desc.light_group,
                .flags          = desc.flags,
            }
        );
        if (!status) {
            m_handles->instances.release(handle);
            return status;
        }

        return handle;
    }

    Status PacketWriter::remove_instance(InstanceHandle instance) noexcept {
        WG_ASSERT(m_handles->instances.is_valid(instance), "The instance was already removed");
        return push(m_removed, instance);
    }

    Status PacketWriter::set_transform(InstanceHandle instance, const Affine3& transform) noexcept {
        WG_ASSERT(m_handles->instances.is_valid(instance), "The instance was already removed");
        return push(m_transforms, {.handle = instance, .transform = transform});
    }

    Status PacketWriter::set_custom(InstanceHandle instance, const Vec4& custom) noexcept {
        WG_ASSERT(m_handles->instances.is_valid(instance), "The instance was already removed");
        return push(m_customs, {.handle = instance, .custom = custom});
    }

    Status PacketWriter::set_flags(InstanceHandle instance, InstanceFlags flags) noexcept {
        WG_ASSERT(m_handles->instances.is_valid(instance), "The instance was already removed");
        return push(m_flags, {.handle = instance, .flags = flags});
    }

    template<typename T, typename Desc>
    Status PacketWriter::remove_object(detail::ObjectChanges<T, Desc>& changes, Handle<T> handle) noexcept {
        WG_ASSERT(m_handles->get<T>().is_valid(handle), "The object was already removed");
        return push(changes.removed, handle);
    }

    template<typename T, typename Desc>
    Status
    PacketWriter::set_object(detail::ObjectChanges<T, Desc>& changes, Handle<T> handle, const Desc& desc) noexcept {
        WG_ASSERT(m_handles->get<T>().is_valid(handle), "The object was already removed");
        return push(changes.changed, {.handle = handle, .desc = desc});
    }

    namespace {

        /** @brief Reserve a handle and set the first values. */
        template<typename T, typename F>
        [[nodiscard]] Result<Handle<T>>
        add_object(detail::SceneHandles& handles, [[maybe_unused]] StringView setting, F&& set) noexcept {
            const Handle<T> handle = handles.get<T>().reserve();
            if (!handle) {
                WG_LOG_ERROR(LOG_RENDER, "The scene is full. Raise render.{}", setting);
                return StatusCode::OutOfCapacity;
            }

            if (const Status status = set(handle); !status) {
                handles.get<T>().release(handle);
                return status;
            }

            return handle;
        }

        [[maybe_unused]] constexpr f32 MAX_SPOT_ANGLE = 1.55f;

    } // namespace

    Result<LightHandle> PacketWriter::add_light(const LightDesc& desc) noexcept {
        return add_object<Light>(*m_handles, "max_lights", [&](LightHandle handle) { return set_light(handle, desc); });
    }

    Status PacketWriter::remove_light(LightHandle light) noexcept {
        return remove_object(m_lights, light);
    }

    Status PacketWriter::set_light(LightHandle light, const LightDesc& desc) noexcept {
        WG_ASSERT(desc.range > 0.0f && desc.intensity >= 0.0f, "A light needs a range and no negative intensity");
        WG_VERIFY(desc.light_group < LightGroups::LAMP_COUNT, "Unknown light group");
        WG_ASSERT(
            desc.type != LightType::Spot || (desc.outer_angle > 0.0f && desc.outer_angle < MAX_SPOT_ANGLE),
            "The angle of a spot light must be less than 90 degrees"
        );
        return set_object(m_lights, light, desc);
    }

    Result<DecalHandle> PacketWriter::add_decal(const DecalInstanceDesc& desc) noexcept {
        return add_object<DecalInstance>(*m_handles, "max_decals", [&](DecalHandle handle) {
            return set_decal(handle, desc);
        });
    }

    Status PacketWriter::remove_decal(DecalHandle decal) noexcept {
        return remove_object(m_decals, decal);
    }

    Status PacketWriter::set_decal(DecalHandle decal, const DecalInstanceDesc& desc) noexcept {
        return set_object(m_decals, decal, desc);
    }

    Result<FakeLightHandle> PacketWriter::add_fake_light(const FakeLightDesc& desc) noexcept {
        return add_object<FakeLight>(*m_handles, "max_fake_lights", [&](FakeLightHandle handle) {
            return set_fake_light(handle, desc);
        });
    }

    Status PacketWriter::remove_fake_light(FakeLightHandle light) noexcept {
        return remove_object(m_fake_lights, light);
    }

    Status PacketWriter::set_fake_light(FakeLightHandle light, const FakeLightDesc& desc) noexcept {
        WG_ASSERT(desc.range > 0.0f && desc.intensity >= 0.0f, "A light needs a range and no negative intensity");
        WG_ASSERT(
            desc.type != LightType::Spot || (desc.outer_angle > 0.0f && desc.outer_angle < MAX_SPOT_ANGLE),
            "The angle of a spot light must be less than 90 degrees"
        );
        return set_object(m_fake_lights, light, desc);
    }

    Result<FlareHandle> PacketWriter::add_flare(const FlareDesc& desc) noexcept {
        return add_object<Flare>(*m_handles, "max_flares", [&](FlareHandle handle) { return set_flare(handle, desc); });
    }

    Status PacketWriter::remove_flare(FlareHandle flare) noexcept {
        return remove_object(m_flares, flare);
    }

    Status PacketWriter::set_flare(FlareHandle flare, const FlareDesc& desc) noexcept {
        return set_object(m_flares, flare, desc);
    }

    Result<ProbeVolumeHandle> PacketWriter::add_probe_volume(const ProbeVolumeDesc& desc) noexcept {
        return add_object<ProbeVolume>(*m_handles, "max_probe_volumes", [&](ProbeVolumeHandle handle) {
            return set_probe_volume(handle, desc);
        });
    }

    Status PacketWriter::remove_probe_volume(ProbeVolumeHandle volume) noexcept {
        return remove_object(m_probe_volumes, volume);
    }

    Status PacketWriter::set_probe_volume(ProbeVolumeHandle volume, const ProbeVolumeDesc& desc) noexcept {
        return set_object(m_probe_volumes, volume, desc);
    }

    Result<ReflectionProbeHandle> PacketWriter::add_reflection_probe(const ReflectionProbeDesc& desc) noexcept {
        return add_object<ReflectionProbe>(*m_handles, "max_reflection_probes", [&](ReflectionProbeHandle handle) {
            return set_reflection_probe(handle, desc);
        });
    }

    Status PacketWriter::remove_reflection_probe(ReflectionProbeHandle probe) noexcept {
        return remove_object(m_reflection_probes, probe);
    }

    Status PacketWriter::set_reflection_probe(ReflectionProbeHandle probe, const ReflectionProbeDesc& desc) noexcept {
        return set_object(m_reflection_probes, probe, desc);
    }

    Result<FogVolumeHandle> PacketWriter::add_fog_volume(const FogVolumeDesc& desc) noexcept {
        return add_object<FogVolume>(*m_handles, "max_fog_volumes", [&](FogVolumeHandle handle) {
            return set_fog_volume(handle, desc);
        });
    }

    Status PacketWriter::remove_fog_volume(FogVolumeHandle volume) noexcept {
        return remove_object(m_fog_volumes, volume);
    }

    Status PacketWriter::set_fog_volume(FogVolumeHandle volume, const FogVolumeDesc& desc) noexcept {
        return set_object(m_fog_volumes, volume, desc);
    }

    Status
    PacketWriter::set_material_parameter(Handle<MaterialInstance> material, StringId name, const Vec4& value) noexcept {
        return push(m_parameters, {.material = material, .name = name, .value = value});
    }

    Status PacketWriter::set_material_texture(
        Handle<MaterialInstance> material,
        StringId                 name,
        Handle<Texture>          texture
    ) noexcept {
        return push(m_textures, {.material = material, .name = name, .texture = texture});
    }

    void PacketWriter::clear() noexcept {
        m_added.clear();
        m_removed.clear();
        m_transforms.clear();
        m_customs.clear();
        m_flags.clear();
        m_lights            = {};
        m_decals            = {};
        m_fake_lights       = {};
        m_flares            = {};
        m_probe_volumes     = {};
        m_reflection_probes = {};
        m_fog_volumes       = {};
        m_parameters.clear();
        m_textures.clear();
    }

    void FramePacket::initialize(PageAllocator& pages, detail::SceneHandles& handles) noexcept {
        m_memory.initialize(pages);
        for (PacketWriter& writer : m_writers) {
            writer.m_memory  = &m_memory;
            writer.m_handles = &handles;
        }
    }

    void FramePacket::clear() noexcept {
        for (PacketWriter& writer : m_writers) {
            writer.clear();
        }

        m_memory.clear();
        m_sun.reset();
        m_environment.reset();
        m_light_groups.reset();
        m_view.reset();
        m_screen_effects = {};
#if WG_ENABLE_NON_RETAIL
        m_debug_lines  = {};
        m_debug_shapes = {};
        m_debug_texts  = {};
#endif
        m_is_applied = false;
    }

    template<typename T>
    Span<T> FramePacket::copy(Span<const T> items) noexcept {
        if (items.empty()) {
            return {};
        }

        void* const memory = m_memory.try_allocate(items.size_bytes(), alignof(T));
        if (memory == nullptr) {
            return {};
        }

        T* const copies = static_cast<T*>(memory);
        std::uninitialized_copy(items.begin(), items.end(), copies);
        return {copies, items.size()};
    }

    Status FramePacket::set_screen_effects(Span<const ActiveScreenEffect> effects) noexcept {
        const Span<ActiveScreenEffect> copies      = copy(effects);
        bool                           is_complete = copies.size() == effects.size();
        for (ActiveScreenEffect& effect : copies) {
            const usize count = effect.parameters.size();
            effect.parameters = copy(effect.parameters);
            is_complete       = is_complete && effect.parameters.size() == count;
        }

        m_screen_effects = copies;
        return is_complete ? StatusCode::Ok : StatusCode::OutOfCapacity;
    }

#if WG_ENABLE_NON_RETAIL
    void FramePacket::set_debug_shapes(
        Span<const debug_draw::DebugLine>  lines,
        Span<const debug_draw::DebugShape> shapes,
        Span<const debug_draw::DebugText>  texts
    ) noexcept {
        m_debug_lines  = copy(lines);
        m_debug_shapes = copy(shapes);
        m_debug_texts  = copy(texts);
    }
#endif

} // namespace wmoge::render
