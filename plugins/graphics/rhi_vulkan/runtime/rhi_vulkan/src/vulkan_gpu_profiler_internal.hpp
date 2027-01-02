// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_context_internal.hpp"
#include "vulkan_native_internal.hpp"
#include "vulkan_resources_internal.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/backend/gpu_profiler.hpp>
#include <wmoge/rhi/submission.hpp>

#if WG_RHI_MEASURES_REGIONS
    #include <wmoge/core/containers/array.hpp>

    #include <array>
#endif

namespace wmoge::rhi_vulkan {

#if WG_RHI_MEASURES_REGIONS
    /** @brief Writes and reads the timestamps of the shared profiler. */
    class VulkanGpuProfiler {
    public:
        using RegionList = rhi::backend::GpuProfiler::RegionList;

        VulkanGpuProfiler(VulkanContext& context, Allocator& allocator) noexcept
            : m_context(context),
              m_profiler(allocator, rhi::backend::GpuApi::Vulkan),
              m_results(allocator) {}

        Status initialize(u32 frames_in_flight) noexcept;
        void shutdown() noexcept;

        /** @brief Send the times of the slot's earlier frame, which the GPU has finished. */
        void begin_frame(u32 frame_slot) noexcept;

        /** @brief Recording is safe from any thread, with one list per command buffer. */
        void begin_region(VkCommandBuffer native, rhi::QueueType queue, RegionList& regions, StringView name) noexcept;
        void end_region(VkCommandBuffer native, RegionList& regions) noexcept;

        /** @brief Announce the regions of a submitted command buffer in execution order. */
        void submit(rhi::QueueType queue, const RegionList& regions) noexcept { m_profiler.submit(queue, regions); }

        [[nodiscard]] Span<const rhi::RegionTime> get_times() const noexcept { return m_profiler.get_times(); }

    private:
        static constexpr u32 MAX_TIMESTAMPS = rhi::backend::GpuProfiler::MAX_TIMESTAMPS;

        Status add_queue(rhi::QueueType queue) noexcept;
        void write(VkCommandBuffer native, u32 timestamp, VkPipelineStageFlags2 stage) noexcept;

    private:
        VulkanContext&                                m_context;
        rhi::backend::GpuProfiler                     m_profiler;
        Array<rhi::backend::GpuTimestamp>             m_results;
        std::array<VkQueryPool, MAX_FRAMES_IN_FLIGHT> m_pools{}; ///< Empty without support.
        u32                                           m_slot = 0;
    };
#else
    /** @brief Profiling is compiled out. */
    class VulkanGpuProfiler {
    public:
        class RegionList {};

        VulkanGpuProfiler(VulkanContext&, Allocator&) noexcept {}

        Status initialize(u32) noexcept { return StatusCode::Ok; }
        void shutdown() noexcept {}
        void begin_frame(u32) noexcept {}
        void begin_region(VkCommandBuffer, rhi::QueueType, RegionList&, StringView) noexcept {}
        void end_region(VkCommandBuffer, RegionList&) noexcept {}
        void submit(rhi::QueueType, const RegionList&) noexcept {}
        [[nodiscard]] Span<const rhi::RegionTime> get_times() const noexcept { return {}; }
    };
#endif

} // namespace wmoge::rhi_vulkan
