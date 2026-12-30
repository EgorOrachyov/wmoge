// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "null/null_resources_internal.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/stats.hpp>

namespace wmoge::rhi {

    class NullDevice;

    /** @brief Checks the recording rules and drops the commands. */
    class NullCommandBuffer final : public CommandBuffer {
    public:
        enum class State : u8 {
            Free,
            Recording,
            Closed,
        };

        NullCommandBuffer(const NullDevice& device, QueueType queue) noexcept
            : m_device(device),
              m_queue(queue) {}

        void begin() noexcept;
        void recycle() noexcept { m_state = State::Free; }
        [[nodiscard]] State get_state() const noexcept { return m_state; }
        [[nodiscard]] const CommandStats& get_stats() const noexcept { return m_stats; }

        QueueType get_queue() const noexcept override { return m_queue; }
        void close() noexcept override;

        using CommandBuffer::barrier;
        using CommandBuffer::set_root_constants;
        void barrier(Span<const Barrier> barriers) noexcept override;
        void begin_rendering(const RenderingDesc& desc) noexcept override;
        void end_rendering() noexcept override;
        void bind_pipeline(GraphicsPipelineHandle pipeline) noexcept override;
        void bind_pipeline(ComputePipelineHandle pipeline) noexcept override;
        void bind_resources(u32 set, Span<const ResourceBinding> bindings) noexcept override;
        void set_root_constants(Span<const byte> constants) noexcept override;
        void set_viewport(const Viewport& viewport) noexcept override;
        void set_scissor(const ScissorRect& scissor) noexcept override;
        void bind_index_buffer(BufferHandle buffer, u64 offset, IndexFormat format) noexcept override;
        void draw(u32 vertex_count, u32 instance_count, u32 first_vertex, u32 first_instance) noexcept override;
        void draw_indexed(
            u32 index_count,
            u32 instance_count,
            u32 first_index,
            i32 vertex_offset,
            u32 first_instance
        ) noexcept override;
        void draw_indirect(const IndirectDrawDesc& desc) noexcept override;
        void draw_indexed_indirect(const IndirectDrawDesc& desc) noexcept override;
        void draw_mesh(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept override;
        void draw_mesh_indirect(const IndirectDrawDesc& desc) noexcept override;
        void dispatch(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept override;
        void dispatch_indirect(BufferHandle arguments, u64 offset) noexcept override;
        void copy_buffer(const BufferCopy& copy) noexcept override;
        void copy_buffer_to_texture(const BufferTextureCopy& copy) noexcept override;
        void copy_texture_to_buffer(const BufferTextureCopy& copy) noexcept override;
        void copy_texture(const TextureCopy& copy) noexcept override;
        void fill_buffer(BufferHandle buffer, u64 offset, u64 size, u32 value) noexcept override;
        void begin_region(StringView name) noexcept override;
        void end_region() noexcept override;

    private:
        /** @brief Return false if the device is lost and the command must be ignored. */
        [[nodiscard]] bool can_record() const noexcept;
        [[nodiscard]] bool can_record_outside_rendering() const noexcept;

        static void count([[maybe_unused]] u32& counter, [[maybe_unused]] usize amount = 1) noexcept {
#if WG_ENABLE_STATS
            counter += static_cast<u32>(amount);
#endif
        }

        void set_pipeline(const NullPipeline& pipeline, bool is_compute) noexcept;
        void check_binding(const NullSetLayout& layout, const ResourceBinding& binding) const noexcept;
        void check_buffer_binding(const ResourceBinding& binding, BufferUsage usage) const noexcept;
        void check_pipeline_inputs() const noexcept;
        void check_draw(bool is_mesh) const noexcept;
        void check_indexed_draw() const noexcept;
        void check_indirect_draw(const IndirectDrawDesc& desc, u32 entry_size) const noexcept;
        void check_buffer(BufferHandle buffer, BufferUsage usage, u64 offset, u64 size) const noexcept;
        void check_buffer_texture_copy(
            const BufferTextureCopy& copy,
            BufferUsage              buffer_usage,
            TextureUsage             texture_usage
        ) const noexcept;

        /** @brief Check a region and return its actual extent. */
        Extent3D check_region(const TextureRegion& region, TextureUsage usage) const noexcept;

    private:
        const NullDevice& m_device;
        const QueueType   m_queue;
        State             m_state = State::Free;

        NullPipeline m_pipeline; ///< Copied, because it may be destroyed while recording continues.
        bool         m_has_pipeline       = false;
        bool         m_is_compute         = false;
        bool         m_is_rendering       = false;
        bool         m_has_viewport       = false;
        bool         m_has_scissor        = false;
        bool         m_has_index_buffer   = false;
        bool         m_has_root_constants = false;
        u32          m_region_depth       = 0;

        std::array<bool, RESOURCE_SET_COUNT> m_bound_sets{};
        CommandStats                         m_stats; ///< Since the last begin. Zero without WG_ENABLE_STATS.

        std::array<Format, MAX_COLOR_TARGETS> m_color_formats{};
        u32                                   m_color_count        = 0;
        Format                                m_depth_format       = Format::Undefined;
        bool                                  m_is_depth_read_only = false;
    };

} // namespace wmoge::rhi
