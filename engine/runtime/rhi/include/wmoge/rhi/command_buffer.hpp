// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/barrier.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/stats.hpp>
#include <wmoge/rhi/submission.hpp>

#include <array>
#include <memory>
#include <type_traits>

namespace wmoge::rhi {

    enum class LoadOp : u8 {
        Load,
        Clear,
        DontCare, ///< The previous contents become undefined.
    };

    enum class StoreOp : u8 {
        Store,
        DontCare, ///< The contents become undefined after rendering.
    };

    struct ColorAttachment {
        TextureViewHandle  view;
        LoadOp             load  = LoadOp::Load;
        StoreOp            store = StoreOp::Store;
        std::array<f32, 4> clear_color{}; ///< Linear RGBA.
    };

    struct DepthAttachment {
        TextureViewHandle view; ///< Null without a depth target.
        LoadOp            depth_load    = LoadOp::Load;
        StoreOp           depth_store   = StoreOp::Store;
        LoadOp            stencil_load  = LoadOp::DontCare;
        StoreOp           stencil_store = StoreOp::DontCare;
        f32               clear_depth   = 0.0f; ///< The far plane.
        u8                clear_stencil = 0;
        bool              is_read_only  = false; ///< Use the DepthRead state, so shaders can sample the texture.
    };

    /** @brief Attachments of equal size, in the order of the pipeline's color targets. */
    struct RenderingDesc {
        Span<const ColorAttachment> colors;
        DepthAttachment             depth;
    };

    /** @brief Region in pixels from the top-left corner. */
    struct Viewport {
        f32 x         = 0.0f;
        f32 y         = 0.0f;
        f32 width     = 0.0f;
        f32 height    = 0.0f;
        f32 min_depth = 0.0f;
        f32 max_depth = 1.0f;
    };

    /** @brief Pixels from the top-left corner. */
    struct ScissorRect {
        u32 x      = 0;
        u32 y      = 0;
        u32 width  = 0;
        u32 height = 0;
    };

    /** @brief GPU layout of one entry for draw_indirect. */
    struct DrawArguments {
        u32 vertex_count   = 0;
        u32 instance_count = 0;
        u32 first_vertex   = 0;
        u32 first_instance = 0;
    };

    /** @brief GPU layout of one entry for draw_indexed_indirect. */
    struct DrawIndexedArguments {
        u32 index_count    = 0;
        u32 instance_count = 0;
        u32 first_index    = 0;
        i32 vertex_offset  = 0;
        u32 first_instance = 0;
    };

    /** @brief GPU layout of one entry for dispatch_indirect and draw_mesh_indirect. */
    struct DispatchArguments {
        u32 group_count_x = 0;
        u32 group_count_y = 0;
        u32 group_count_z = 0;
    };

    static_assert(sizeof(DrawArguments) == 16 && sizeof(DrawIndexedArguments) == 20 && sizeof(DispatchArguments) == 12);

    /** @brief Source of several draws. All offsets are multiples of four. */
    struct IndirectDrawDesc {
        BufferHandle arguments;
        u64          offset     = 0;
        u32          draw_count = 1; ///< Maximum if a count buffer is given.
        u32          stride     = 0; ///< Bytes between entries. Zero for tightly packed entries.
        BufferHandle count;          ///< Optional 32-bit draw count written by the GPU.
        u64          count_offset = 0;
    };

    struct BufferCopy {
        BufferHandle source;
        u64          source_offset = 0;
        BufferHandle destination;
        u64          destination_offset = 0;
        u64          size               = 0;
    };

    /** @brief Region of one mip. Compressed textures need whole blocks, except at the edges. */
    struct TextureRegion {
        TextureHandle texture;
        u32           mip         = 0;
        u32           base_layer  = 0;
        u32           layer_count = 1;
        Offset3D      offset;
        Extent3D      extent; ///< Zero width selects the rest of the mip.
    };

    /** @brief The buffer holds tightly packed rows, slices and layers at an offset that is a multiple of 16. */
    struct BufferTextureCopy {
        BufferHandle  buffer;
        u64           buffer_offset = 0;
        TextureRegion region;
    };

    /** @brief Both textures have the same format. The extent comes from the source. */
    struct TextureCopy {
        TextureRegion source;
        TextureHandle destination;
        u32           destination_mip        = 0;
        u32           destination_base_layer = 0;
        Offset3D      destination_offset;
    };

    /**
     * @brief Records GPU commands for one frame. The device owns it.
     *
     * Bind a pipeline before its resources and root constants. Binding another pipeline drops the root constants and
     * all sets with different declarations. The viewport, scissor and index buffer remain until changed.
     * Dispatches, copies and barriers are only valid outside rendering. Stale handles are fatal in every build, other
     * misuse in Debug and Development. After a device loss recording has no effect.
     *
     * @par Thread safety
     * Use from one thread at a time.
     */
    class CommandBuffer {
    public:
        CommandBuffer() = default;

        CommandBuffer(const CommandBuffer&)            = delete;
        CommandBuffer& operator=(const CommandBuffer&) = delete;

        [[nodiscard]] virtual QueueType get_queue() const noexcept = 0;

        /** @brief Finish recording. Submit or discard the command buffer before its frame ends. */
        virtual void close() noexcept = 0;

        /** @brief Every barrier takes effect between the commands before and after the call. */
        virtual void barrier(Span<const Barrier> barriers) noexcept = 0;

        void barrier(const Barrier& single) noexcept { barrier(Span<const Barrier>(&single, 1)); }

        virtual void begin_rendering(const RenderingDesc& desc) noexcept = 0;
        virtual void end_rendering() noexcept                            = 0;

        virtual void bind_pipeline(GraphicsPipelineHandle pipeline) noexcept = 0;
        virtual void bind_pipeline(ComputePipelineHandle pipeline) noexcept  = 0;

        /**
         * @brief Fill set 1 or 2 with a resource for every slot that the pipeline declares there.
         * A set stays bound while later pipelines of the same kind declare the same slots in it and all lower sets.
         * Bind sets once per pass, never for each object.
         */
        virtual void bind_resources(u32 set, Span<const ResourceBinding> bindings) noexcept = 0;

        /** @brief Provide all root constants of the bound pipeline. Repeat it after binding another one. */
        virtual void set_root_constants(Span<const byte> constants) noexcept = 0;

        template<typename T>
            requires(
                std::is_class_v<T> && std::is_trivially_copyable_v<T> && !std::is_convertible_v<T, Span<const byte>>
            )
        void set_root_constants(const T& constants) noexcept {
            static_assert(sizeof(T) <= MAX_ROOT_CONSTANT_SIZE && sizeof(T) % 4 == 0);
            set_root_constants(std::as_bytes(Span<const T>(std::addressof(constants), 1)));
        }

        virtual void set_viewport(const Viewport& viewport) noexcept                                 = 0;
        virtual void set_scissor(const ScissorRect& scissor) noexcept                                = 0;
        virtual void bind_index_buffer(BufferHandle buffer, u64 offset, IndexFormat format) noexcept = 0;

        virtual void
        draw(u32 vertex_count, u32 instance_count = 1, u32 first_vertex = 0, u32 first_instance = 0) noexcept = 0;

        virtual void draw_indexed(
            u32 index_count,
            u32 instance_count = 1,
            u32 first_index    = 0,
            i32 vertex_offset  = 0,
            u32 first_instance = 0
        ) noexcept = 0;

        virtual void draw_indirect(const IndirectDrawDesc& desc) noexcept         = 0;
        virtual void draw_indexed_indirect(const IndirectDrawDesc& desc) noexcept = 0;

        /** @brief Run groups of the pipeline's mesh shader. */
        virtual void draw_mesh(u32 group_count_x, u32 group_count_y = 1, u32 group_count_z = 1) noexcept = 0;
        virtual void draw_mesh_indirect(const IndirectDrawDesc& desc) noexcept                           = 0;

        virtual void dispatch(u32 group_count_x, u32 group_count_y = 1, u32 group_count_z = 1) noexcept = 0;
        virtual void dispatch_indirect(BufferHandle arguments, u64 offset) noexcept                     = 0;

        virtual void copy_buffer(const BufferCopy& copy) noexcept                   = 0;
        virtual void copy_buffer_to_texture(const BufferTextureCopy& copy) noexcept = 0;
        virtual void copy_texture_to_buffer(const BufferTextureCopy& copy) noexcept = 0;
        virtual void copy_texture(const TextureCopy& copy) noexcept                 = 0;

        /** @brief Repeat a 32-bit value. Offset and size are multiples of four. */
        virtual void fill_buffer(BufferHandle buffer, u64 offset, u64 size, u32 value) noexcept = 0;

        /** @brief Mark commands for graphics debuggers and GPU profiling. Prefer WG_RHI_REGION. */
        virtual void begin_region(StringView name) noexcept = 0;
        virtual void end_region() noexcept                  = 0;

    protected:
        ~CommandBuffer() = default;
    };

    /** @brief Marks all commands recorded during its lifetime. */
    class CommandRegion {
    public:
        CommandRegion(CommandBuffer& command_buffer, StringView name) noexcept
            : m_command_buffer(command_buffer) {
            m_command_buffer.begin_region(name);
        }

        ~CommandRegion() { m_command_buffer.end_region(); }

        CommandRegion(const CommandRegion&)            = delete;
        CommandRegion& operator=(const CommandRegion&) = delete;

    private:
        CommandBuffer& m_command_buffer;
    };

} // namespace wmoge::rhi

/** @brief Mark the commands recorded until the end of the scope. Compiled out in Shipping without profiling. */
#if WG_RHI_MEASURES_REGIONS
    #define WG_DETAIL_RHI_REGION_NAME(line) wg_rhi_region_##line
    #define WG_DETAIL_RHI_REGION(cmd, name, line)                                                                      \
        const ::wmoge::rhi::CommandRegion WG_DETAIL_RHI_REGION_NAME(line)((cmd), (name))
    #define WG_RHI_REGION(cmd, name) WG_DETAIL_RHI_REGION(cmd, name, __LINE__)
#else
    #define WG_RHI_REGION(cmd, name) ((void)0)
#endif
