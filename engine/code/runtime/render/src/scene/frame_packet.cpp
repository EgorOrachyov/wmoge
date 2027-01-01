// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "handle_table_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/render/frame_packet.hpp>

#include <cstring>

namespace wmoge::render {

    void* detail::PacketMemory::try_allocate(usize size, usize alignment) noexcept {
        // Reserving the worst case keeps the allocation a single atomic operation.
        const usize reserved = size + alignment - 1;
        const usize start    = m_used.fetch_add(reserved, std::memory_order_relaxed);
        if (start > m_storage.size || reserved > m_storage.size - start) {
            m_used.fetch_sub(reserved, std::memory_order_relaxed);
            return nullptr;
        }

        const auto address = reinterpret_cast<uptr>(m_storage.data + start);
        return m_storage.data + start + (alignment - address % alignment) % alignment;
    }

    template<typename T>
    Status PacketWriter::push(detail::PacketList<T>& list, const T& value) noexcept {
        WG_VERIFY(m_memory != nullptr, "Get writers only from packets of a scene");
        if (list.try_push(*m_memory, value) != nullptr) {
            return StatusCode::Ok;
        }

        WG_LOG_ERROR(LOG_RENDER, "A frame changes too many objects. Raise render.packet_memory_mb");
        return StatusCode::OutOfCapacity;
    }

    Result<InstanceHandle> PacketWriter::add_instance(const MeshInstanceDesc& desc) noexcept {
        WG_VERIFY(desc.mesh && !desc.materials.empty(), "An instance needs a mesh and materials");
        WG_VERIFY(desc.deformation == Deformation::Static, "Only static instances are implemented");

        const usize bytes     = desc.materials.size_bytes();
        void* const materials = m_memory->try_allocate(bytes, alignof(Handle<MaterialInstance>));
        if (materials == nullptr) {
            WG_LOG_ERROR(LOG_RENDER, "A frame changes too many objects. Raise render.packet_memory_mb");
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

    Result<LightHandle> PacketWriter::add_light(const LightDesc& desc) noexcept {
        const LightHandle handle = m_handles->lights.reserve();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "The scene has too many lights. Raise render.max_lights");
            return StatusCode::OutOfCapacity;
        }

        if (const Status status = set_light(handle, desc); !status) {
            m_handles->lights.release(handle);
            return status;
        }

        return handle;
    }

    Status PacketWriter::remove_light(LightHandle light) noexcept {
        WG_ASSERT(m_handles->lights.is_valid(light), "The light was already removed");
        return push(m_removed_lights, light);
    }

    Status PacketWriter::set_light(LightHandle light, const LightDesc& desc) noexcept {
        WG_ASSERT(m_handles->lights.is_valid(light), "The light was already removed");
        WG_ASSERT(desc.range > 0.0f && desc.intensity >= 0.0f, "A light needs a range and no negative intensity");
        WG_ASSERT(
            desc.type != LightType::Spot || (desc.outer_angle > 0.0f && desc.outer_angle < 1.55f),
            "The angle of a spot light must be less than 90 degrees"
        );
        return push(m_lights, {.handle = light, .desc = desc});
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
        m_removed_lights.clear();
        m_lights.clear();
        m_parameters.clear();
        m_textures.clear();
    }

    void FramePacket::initialize(MemoryBlock storage, detail::SceneHandles& handles) noexcept {
        m_memory.reset(storage);
        for (PacketWriter& writer : m_writers) {
            writer.m_memory  = &m_memory;
            writer.m_handles = &handles;
        }
    }

    void FramePacket::clear() noexcept {
        for (PacketWriter& writer : m_writers) {
            writer.clear();
        }

        m_memory.reset(m_memory.get_storage());
        m_sun.reset();
        m_environment.reset();
        m_view.reset();
#if WG_ENABLE_NON_RETAIL
        m_debug_lines  = {};
        m_debug_shapes = {};
        m_debug_texts  = {};
#endif
        m_is_applied = false;
    }

#if WG_ENABLE_NON_RETAIL
    template<typename T>
    Span<const T> FramePacket::copy(Span<const T> items) noexcept {
        if (items.empty()) {
            return {};
        }

        void* const memory = m_memory.try_allocate(items.size_bytes(), alignof(T));
        if (memory == nullptr) {
            WG_LOG_ERROR(LOG_RENDER, "No space for debug shapes. Raise render.packet_memory_mb");
            return {};
        }

        T* const copies = static_cast<T*>(memory);
        std::uninitialized_copy(items.begin(), items.end(), copies);
        return {copies, items.size()};
    }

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
