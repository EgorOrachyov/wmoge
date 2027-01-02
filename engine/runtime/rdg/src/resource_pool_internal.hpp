// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "graph_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/memory/linear_allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/status.hpp>

namespace wmoge::rdg::detail {

    /** @brief Temporary resources and the known states of imported ones. Both survive the frame. */
    class ResourcePool {
    public:
        ResourcePool(Allocator& allocator, rhi::Device& device) noexcept
            : m_allocator(allocator),
              m_device(device),
              m_textures(allocator),
              m_buffers(allocator),
              m_known_textures(allocator),
              m_known_buffers(allocator) {}
        ~ResourcePool();

        ResourcePool(const ResourcePool&)            = delete;
        ResourcePool& operator=(const ResourcePool&) = delete;

        Status initialize(const RenderGraphDesc& desc) noexcept;

        /** @brief Forget which resources an earlier compilation of the frame has assigned. */
        void begin_compile() noexcept;

        /**
         * @brief Assign a free resource, creating one if none fits. The cells start without contents.
         * A full pool replaces the resource that is unused for longest.
         */
        Status acquire(ResourceNode& resource, LinearAllocator& scratch) noexcept;
        void release(const ResourceNode& resource) noexcept;

        /** @brief View of a part of a temporary texture, created once. */
        [[nodiscard]] Result<rhi::TextureViewHandle>
        get_view(const ResourceNode& resource, const rhi::TextureRange& range) noexcept;

        /** @brief Keep the final states of the submitted graph and destroy resources without recent use. */
        void end_frame(const ResourceNode* first_resource) noexcept;

        [[nodiscard]] u64 get_memory() const noexcept { return m_memory; }

        /** @brief Null for a resource that no graph has imported yet and without assertions. */
        [[nodiscard]] const CellState* find_known_state(const ResourceNode& resource) const noexcept;
        void set_known_state(rhi::TextureHandle texture, const CellState& state) noexcept;
        void set_known_state(rhi::BufferHandle buffer, const CellState& state) noexcept;

    private:
        struct View {
            rhi::TextureRange      range;
            rhi::TextureViewHandle handle;
        };

        struct Texture {
            rhi::TextureDesc   desc; ///< Without its name.
            rhi::TextureHandle handle;
            u64                memory     = 0;
            u64                last_frame = 0;
            Cell*              cells      = nullptr; ///< Null unless the current graph uses it.
            bool               is_busy    = false;
            Array<CellState>   states; ///< One for each mip of each layer.
            Array<View>        views;
        };

        struct Buffer {
            rhi::BufferDesc   desc; ///< Without its name.
            rhi::BufferHandle handle;
            u64               last_frame = 0;
            Cell*             cells      = nullptr;
            bool              is_busy    = false;
            CellState         state;
        };

        struct KnownState : CellState {
            u64 last_frame = 0;
        };

        [[nodiscard]] Result<u32> find_or_create(const rhi::TextureDesc& desc) noexcept;
        [[nodiscard]] Result<u32> find_or_create(const rhi::BufferDesc& desc) noexcept;

        template<typename Handle>
        void remember(HashMap<Handle, KnownState>& states, Handle handle, const CellState& state) noexcept;

    private:
        Allocator&     m_allocator;
        rhi::Device&   m_device;
        Array<Texture> m_textures;
        Array<Buffer>  m_buffers;
        u64            m_memory            = 0;
        u64            m_frame             = 0; ///< Counts submitted graphs.
        u32            m_max_unused_frames = 0;

        HashMap<rhi::TextureHandle, KnownState> m_known_textures; ///< Empty without assertions.
        HashMap<rhi::BufferHandle, KnownState>  m_known_buffers;
    };

} // namespace wmoge::rdg::detail
