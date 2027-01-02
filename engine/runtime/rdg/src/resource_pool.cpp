// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "resource_pool_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/format.hpp>

#include <algorithm>

namespace wmoge::rdg::detail {

    namespace {

        [[nodiscard]] u64 get_size(const rhi::TextureDesc& desc) noexcept {
            u64 size = 0;
            for (u32 mip = 0; mip < desc.mip_count; ++mip) {
                const rhi::Extent3D extent = rhi::get_mip_extent(desc.extent, mip);
                size += rhi::get_region_size(desc.format, extent.width, extent.height, extent.depth);
            }

            return size * desc.layer_count;
        }

        [[nodiscard]] bool is_equal(const rhi::TextureDesc& lhs, const rhi::TextureDesc& rhs) noexcept {
            return lhs.type == rhs.type && lhs.format == rhs.format && lhs.extent == rhs.extent
                   && lhs.mip_count == rhs.mip_count && lhs.layer_count == rhs.layer_count && lhs.usage == rhs.usage;
        }

        /** @brief Start the next user of a resource. The old states remain, so its first barrier waits for them. */
        void drop_contents(Span<Cell> cells) noexcept {
            for (Cell& cell : cells) {
                cell.open          = nullptr;
                cell.has_contents  = false;
                cell.needs_discard = true;
            }
        }

        [[nodiscard]] Cell* allocate_cells(LinearAllocator& scratch, usize count) noexcept {
            auto* const cells = static_cast<Cell*>(scratch.allocate(count * sizeof(Cell), alignof(Cell)));
            std::uninitialized_value_construct_n(cells, count);
            return cells;
        }

        /** @brief Find the resource that is unused for longest. Null if the current graph uses all of them. */
        template<typename T>
        [[nodiscard]] T* find_unused(Array<T>& resources) noexcept {
            T* oldest = nullptr;
            for (T& resource : resources) {
                if (resource.cells == nullptr && (oldest == nullptr || resource.last_frame < oldest->last_frame)) {
                    oldest = &resource;
                }
            }

            return oldest;
        }

    } // namespace

    ResourcePool::~ResourcePool() {
        for (const Texture& texture : m_textures) {
            m_device.destroy(texture.handle);
        }

        for (const Buffer& buffer : m_buffers) {
            m_device.destroy(buffer.handle);
        }
    }

    Status ResourcePool::initialize(const RenderGraphDesc& desc) noexcept {
        m_max_unused_frames = desc.max_unused_frames;
        WG_TRY(m_textures.try_reserve(desc.max_textures, WG_ALLOC_META("rdg_textures")));
        WG_TRY(m_buffers.try_reserve(desc.max_buffers, WG_ALLOC_META("rdg_buffers")));
#if WG_ENABLE_ASSERTS
        WG_TRY(m_known_textures.try_reserve(desc.max_tracked_resources, WG_ALLOC_META("rdg_known_states")));
        WG_TRY(m_known_buffers.try_reserve(desc.max_tracked_resources, WG_ALLOC_META("rdg_known_states")));
#endif
        return StatusCode::Ok;
    }

    void ResourcePool::begin_compile() noexcept {
        for (Texture& texture : m_textures) {
            texture.cells   = nullptr;
            texture.is_busy = false;
        }

        for (Buffer& buffer : m_buffers) {
            buffer.cells   = nullptr;
            buffer.is_busy = false;
        }
    }

    Status ResourcePool::acquire(ResourceNode& resource, LinearAllocator& scratch) noexcept {
        if (!resource.is_texture) {
            const Result<u32> index = find_or_create(resource.buffer_desc);
            WG_TRY(index.status());
            Buffer& buffer = m_buffers[index.value()];
            if (buffer.cells == nullptr) {
                buffer.cells          = allocate_cells(scratch, 1);
                buffer.cells->current = buffer.state;
            }

            buffer.is_busy      = true;
            resource.buffer     = buffer.handle;
            resource.pool_index = index.value();
            resource.cells      = buffer.cells;
            drop_contents({buffer.cells, 1});
            return StatusCode::Ok;
        }

        const Result<u32> index = find_or_create(resource.texture_desc);
        WG_TRY(index.status());
        Texture& texture   = m_textures[index.value()];
        resource.is_reused = texture.cells != nullptr;
        if (texture.cells == nullptr) {
            texture.cells = allocate_cells(scratch, texture.states.size());
            for (usize i = 0; i < texture.states.size(); ++i) {
                texture.cells[i].current = texture.states[i];
            }
        }

        texture.is_busy      = true;
        resource.texture     = texture.handle;
        resource.pool_index  = index.value();
        resource.cells       = texture.cells;
        resource.cell_mips   = texture.desc.mip_count;
        resource.cell_layers = texture.desc.layer_count;
        drop_contents({texture.cells, texture.states.size()});
        return StatusCode::Ok;
    }

    void ResourcePool::release(const ResourceNode& resource) noexcept {
        (resource.is_texture ? m_textures[resource.pool_index].is_busy : m_buffers[resource.pool_index].is_busy) =
            false;
    }

    Result<u32> ResourcePool::find_or_create(const rhi::TextureDesc& desc) noexcept {
        for (usize i = 0; i < m_textures.size(); ++i) {
            if (!m_textures[i].is_busy && is_equal(m_textures[i].desc, desc)) {
                return static_cast<u32>(i);
            }
        }

        Texture* const replaced = m_textures.full() ? find_unused(m_textures) : nullptr;
        if (m_textures.full() && replaced == nullptr) {
            return StatusCode::OutOfCapacity;
        }

        Array<CellState> states(m_allocator);
        const usize      state_count = static_cast<usize>(desc.mip_count) * desc.layer_count;
        WG_TRY(states.try_reserve(state_count, WG_ALLOC_META("rdg_texture_states")));
        states.resize(state_count);

        const Result<rhi::TextureHandle> handle = m_device.create_texture(desc);
        WG_TRY(handle.status());
        Texture texture{
            .desc       = desc,
            .handle     = handle.value(),
            .memory     = get_size(desc),
            .last_frame = m_frame,
            .states     = std::move(states),
            .views      = Array<View>(m_allocator),
        };
        texture.desc.name = {};
        m_memory += texture.memory;
        if (replaced != nullptr) {
            m_memory -= replaced->memory;
            m_device.destroy(replaced->handle);
            *replaced = std::move(texture);
            return static_cast<u32>(replaced - m_textures.data());
        }

        m_textures.push_back(std::move(texture));
        return static_cast<u32>(m_textures.size() - 1);
    }

    Result<u32> ResourcePool::find_or_create(const rhi::BufferDesc& desc) noexcept {
        const Buffer* best = nullptr;
        for (const Buffer& buffer : m_buffers) {
            if (!buffer.is_busy && buffer.desc.size >= desc.size && buffer.desc.usage.has_all(desc.usage)
                && (best == nullptr || buffer.desc.size < best->desc.size)) {
                best = &buffer;
            }
        }

        if (best != nullptr) {
            return static_cast<u32>(best - m_buffers.data());
        }

        Buffer* const replaced = m_buffers.full() ? find_unused(m_buffers) : nullptr;
        if (m_buffers.full() && replaced == nullptr) {
            return StatusCode::OutOfCapacity;
        }

        const Result<rhi::BufferHandle> handle = m_device.create_buffer(desc);
        WG_TRY(handle.status());
        Buffer buffer{.desc = desc, .handle = handle.value(), .last_frame = m_frame};
        buffer.desc.name = {};
        m_memory += desc.size;
        if (replaced != nullptr) {
            m_memory -= replaced->desc.size;
            m_device.destroy(replaced->handle);
            *replaced = buffer;
            return static_cast<u32>(replaced - m_buffers.data());
        }

        m_buffers.push_back(buffer);
        return static_cast<u32>(m_buffers.size() - 1);
    }

    Result<rhi::TextureViewHandle>
    ResourcePool::get_view(const ResourceNode& resource, const rhi::TextureRange& range) noexcept {
        Texture& texture = m_textures[resource.pool_index];
        for (const View& view : texture.views) {
            if (detail::is_equal(view.range, range)) {
                return view.handle;
            }
        }

        if (texture.views.full()) {
            WG_TRY(texture.views.try_reserve(
                std::max<usize>(texture.views.capacity() * 2, 8),
                WG_ALLOC_META("rdg_texture_views")
            ));
        }

        const bool has_all_layers = range.layer_count == texture.desc.layer_count;
        const auto handle         = m_device.create_view({
            .name    = resource.name.view(),
            .texture = texture.handle,
            .type    = has_all_layers ? texture.desc.type : rhi::TextureType::Texture2D,
            .range   = range,
        });
        WG_TRY(handle.status());
        texture.views.push_back({.range = range, .handle = handle.value()});
        return handle.value();
    }

    void ResourcePool::end_frame(const ResourceNode* first_resource) noexcept {
        for (const ResourceNode* resource = first_resource; resource != nullptr; resource = resource->next) {
            if (resource->is_imported) {
                const CellState state{.state = resource->import.after, .stages = resource->import.after_stages};
                if (resource->is_texture) {
                    set_known_state(resource->texture, state);
                } else {
                    set_known_state(resource->buffer, state);
                }
            }
        }

        ++m_frame;
        for (usize i = m_textures.size(); i-- > 0;) {
            Texture& texture = m_textures[i];
            if (texture.cells != nullptr) {
                texture.last_frame = m_frame;
                for (usize cell = 0; cell < texture.states.size(); ++cell) {
                    texture.states[cell] = texture.cells[cell].current;
                }

                texture.cells = nullptr;
            } else if (m_frame - texture.last_frame >= m_max_unused_frames) {
                m_memory -= texture.memory;
                m_device.destroy(texture.handle);
                m_textures.remove_swap(i);
            }
        }

        for (usize i = m_buffers.size(); i-- > 0;) {
            Buffer& buffer = m_buffers[i];
            if (buffer.cells != nullptr) {
                buffer.last_frame = m_frame;
                buffer.state      = buffer.cells->current;
                buffer.cells      = nullptr;
            } else if (m_frame - buffer.last_frame >= m_max_unused_frames) {
                m_memory -= buffer.desc.size;
                m_device.destroy(buffer.handle);
                m_buffers.remove_swap(i);
            }
        }
    }

    const CellState* ResourcePool::find_known_state(const ResourceNode& resource) const noexcept {
        return resource.is_texture ? static_cast<const CellState*>(m_known_textures.find(resource.texture))
                                   : m_known_buffers.find(resource.buffer);
    }

    void ResourcePool::set_known_state(rhi::TextureHandle texture, const CellState& state) noexcept {
        remember(m_known_textures, texture, state);
    }

    void ResourcePool::set_known_state(rhi::BufferHandle buffer, const CellState& state) noexcept {
        remember(m_known_buffers, buffer, state);
    }

    template<typename Handle>
    void ResourcePool::remember(
        [[maybe_unused]] HashMap<Handle, KnownState>& states,
        [[maybe_unused]] Handle                       handle,
        [[maybe_unused]] const CellState&             state
    ) noexcept {
#if WG_ENABLE_ASSERTS
        if (states.capacity() == 0) {
            return;
        }

        if (states.full() && !states.contains(handle)) {
            const auto oldest =
                std::ranges::min_element(states, {}, [](const auto& entry) { return entry.second.last_frame; });
            states.remove(Handle(oldest->first));
        }

        KnownState known;
        known.state      = state.state;
        known.stages     = state.stages;
        known.last_frame = m_frame;
        states.insert_or_assign(handle, known);
#endif
    }

} // namespace wmoge::rdg::detail
