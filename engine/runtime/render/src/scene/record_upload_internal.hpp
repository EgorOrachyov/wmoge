// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/rhi/device.hpp>

#include <cstring>

namespace wmoge::render::detail {

    /** @brief Buffer that stays on the GPU. Shaders read it between the passes that change it. */
    struct PersistentBuffer {
        rhi::BufferHandle  handle;
        rdg::BufferRef     ref;                                     ///< In the graph of the current frame.
        bool               is_new = true;                           ///< The contents are still undefined.
        rhi::ResourceState state  = rhi::ResourceState::ShaderRead; ///< Between frames.

        Status create(rhi::Device& device, StringView name, u64 size, Flags<rhi::BufferUsage> usage = {}) noexcept;
        void destroy(rhi::Device& device) noexcept;

        /** @brief Add the buffer to a new graph. The first time, clear it to zero. */
        void import(rdg::RenderGraph& graph, StringView name) noexcept;
    };

    /** @brief Pipelines of scene_update_cs. */
    struct UploadPipelines {
        rhi::ComputePipelineHandle copy;
        rhi::ComputePipelineHandle transforms;
    };

    /**
     * @brief Records of equal size in frame memory that a compute shader writes to chosen places of a buffer.
     * Each place may occur once.
     */
    class RecordUpload {
    public:
        struct Destination {
            const PersistentBuffer& buffer;
            u32                     stride = 0; ///< Bytes between records.
            u32                     offset = 0; ///< Bytes from the start of a record.
        };

        /** @brief Return OutOfCapacity if the frame has no memory left. */
        Status initialize(rhi::Device& device, u32 capacity, u32 size) noexcept;

        /** @brief Write the next record in place. */
        [[nodiscard]] Span<byte> add(u32 target) noexcept;

        template<typename T>
        void add(u32 target, const T& value) noexcept {
            const Span<byte> data = add(target);
            WG_VERIFY(data.size() == sizeof(T));
            std::memcpy(data.data(), &value, sizeof(T));
        }

        [[nodiscard]] u32 get_count() const noexcept { return m_count; }
        [[nodiscard]] u64 get_size() const noexcept { return u64{m_count} * (m_size + sizeof(u32)); }

        /** @brief Write the records. Nothing happens without records or without shaders. */
        void add_copy_pass(
            rdg::RenderGraph&      graph,
            rdg::GraphName         name,
            const UploadPipelines& pipelines,
            const Destination&     target
        ) const noexcept;

        /** @brief Move instances. The records are transforms. */
        void add_transform_pass(
            rdg::RenderGraph&      graph,
            const UploadPipelines& pipelines,
            const Destination&     target,
            u32                    frame
        ) const noexcept;

    private:
        void add_pass(
            rdg::RenderGraph&          graph,
            rdg::GraphName             name,
            rhi::ComputePipelineHandle pipeline,
            const Destination&         target,
            u32                        threads_per_record,
            u32                        frame
        ) const noexcept;

    private:
        rhi::FrameData m_memory; ///< All targets, then all records.
        u32            m_first_source = 0;
        u32            m_capacity     = 0;
        u32            m_count        = 0;
        u32            m_size         = 0;
    };

} // namespace wmoge::render::detail
