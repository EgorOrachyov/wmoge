// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/backend/pipeline_layout.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/format.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/stats.hpp>
#include <wmoge/rhi/submission.hpp>

#include <array>

namespace wmoge::rhi::backend {

    struct BufferInfo {
        u64                size = 0;
        Flags<BufferUsage> usage;
    };

    struct TextureInfo {
        TextureDesc desc; ///< Without its name.
        bool        is_swapchain = false;
    };

    struct TextureViewInfo {
        TextureHandle texture;
        TextureRange  range; ///< Resolved.
    };

    /** @brief Properties of a pipeline that commands depend on. */
    struct PipelineInfo {
        PipelineLayout                        layout;
        std::array<Format, MAX_COLOR_TARGETS> color_formats{};
        u32                                   color_count  = 0;
        Format                                depth_format = Format::Undefined;
        bool                                  writes_depth = false;
        bool                                  is_mesh      = false;
    };

    /** @brief Resolves the handles of recorded commands. Called from every recording thread. Stale handles are fatal. */
    class CommandResources {
    public:
        [[nodiscard]] virtual const DeviceCaps& get_caps() const noexcept                           = 0;
        [[nodiscard]] virtual bool is_lost() const noexcept                                         = 0;
        [[nodiscard]] virtual BufferInfo get_info(BufferHandle buffer) const noexcept               = 0;
        [[nodiscard]] virtual TextureInfo get_info(TextureHandle texture) const noexcept            = 0;
        [[nodiscard]] virtual TextureViewInfo get_info(TextureViewHandle view) const noexcept       = 0;
        [[nodiscard]] virtual PipelineInfo get_info(GraphicsPipelineHandle pipeline) const noexcept = 0;
        [[nodiscard]] virtual PipelineInfo get_info(ComputePipelineHandle pipeline) const noexcept  = 0;
        virtual void verify(SamplerHandle sampler) const noexcept                                   = 0;

    protected:
        ~CommandResources() = default;
    };

    /**
     * @brief Recording rules and statistics of one command buffer, shared by all backends.
     * Each command returns false if the device is lost and the backend must ignore it. Handles are checked in every
     * build, other misuse in Debug and Development.
     */
    class CommandChecker {
    public:
        enum class State : u8 {
            Free,
            Recording,
            Closed,
        };

        CommandChecker(const CommandResources& resources, QueueType queue) noexcept
            : m_resources(resources),
              m_queue(queue) {}

        WG_ENGINE_API void begin() noexcept;
        WG_ENGINE_API void close() noexcept;
        void recycle() noexcept { m_state = State::Free; }

        [[nodiscard]] State get_state() const noexcept { return m_state; }
        [[nodiscard]] QueueType get_queue() const noexcept { return m_queue; }
        [[nodiscard]] const CommandStats& get_stats() const noexcept { return m_stats; }

        WG_ENGINE_API bool barrier(Span<const Barrier> barriers) noexcept;
        WG_ENGINE_API bool begin_rendering(const RenderingDesc& desc) noexcept;
        WG_ENGINE_API bool end_rendering() noexcept;
        WG_ENGINE_API bool bind_pipeline(GraphicsPipelineHandle pipeline) noexcept;
        WG_ENGINE_API bool bind_pipeline(ComputePipelineHandle pipeline) noexcept;
        WG_ENGINE_API bool bind_resources(u32 set, Span<const ResourceBinding> bindings) noexcept;
        WG_ENGINE_API bool set_root_constants(Span<const byte> constants) noexcept;
        WG_ENGINE_API bool set_viewport(const Viewport& viewport) noexcept;
        WG_ENGINE_API bool set_scissor() noexcept;
        WG_ENGINE_API bool bind_index_buffer(BufferHandle buffer, u64 offset, IndexFormat format) noexcept;
        WG_ENGINE_API bool draw() noexcept;
        WG_ENGINE_API bool draw_indexed() noexcept;
        WG_ENGINE_API bool draw_indirect(const IndirectDrawDesc& desc) noexcept;
        WG_ENGINE_API bool draw_indexed_indirect(const IndirectDrawDesc& desc) noexcept;
        WG_ENGINE_API bool draw_mesh(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept;
        WG_ENGINE_API bool draw_mesh_indirect(const IndirectDrawDesc& desc) noexcept;
        WG_ENGINE_API bool dispatch(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept;
        WG_ENGINE_API bool dispatch_indirect(BufferHandle arguments, u64 offset) noexcept;
        WG_ENGINE_API bool copy_buffer(const BufferCopy& copy) noexcept;
        WG_ENGINE_API bool copy_buffer_to_texture(const BufferTextureCopy& copy) noexcept;
        WG_ENGINE_API bool copy_texture_to_buffer(const BufferTextureCopy& copy) noexcept;
        WG_ENGINE_API bool copy_texture(const TextureCopy& copy) noexcept;
        WG_ENGINE_API bool fill_buffer(BufferHandle buffer, u64 offset, u64 size) noexcept;
        WG_ENGINE_API bool begin_region() noexcept;
        WG_ENGINE_API bool end_region() noexcept;

    private:
        /** @brief Return false if the device is lost and the command must be ignored. */
        [[nodiscard]] bool can_record() const noexcept;
        [[nodiscard]] bool can_record_outside_rendering() const noexcept;

        static void count([[maybe_unused]] u32& counter, [[maybe_unused]] usize amount = 1) noexcept {
#if WG_ENABLE_STATS
            counter += static_cast<u32>(amount);
#endif
        }

        void set_pipeline(const PipelineInfo& pipeline, bool is_compute) noexcept;
        void check_binding(const SetLayout& layout, const ResourceBinding& binding) const noexcept;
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
        const CommandResources& m_resources;
        const QueueType         m_queue;
        State                   m_state = State::Free;

        PipelineInfo m_pipeline; ///< Copied, because it may be destroyed while recording continues.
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

} // namespace wmoge::rhi::backend
