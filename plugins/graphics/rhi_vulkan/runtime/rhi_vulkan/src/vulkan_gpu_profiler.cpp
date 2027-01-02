// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_gpu_profiler_internal.hpp"

#if WG_RHI_MEASURES_REGIONS

    #include "vulkan_log_internal.hpp"

    #include <wmoge/core/span.hpp>
    #include <wmoge/core/try.hpp>

namespace wmoge::rhi_vulkan {

    namespace {

        [[nodiscard]] StringView get_queue_name(rhi::QueueType queue) noexcept {
            switch (queue) {
                case rhi::QueueType::Compute:
                    return "Vulkan compute";
                case rhi::QueueType::Transfer:
                    return "Vulkan transfer";
                default:
                    return "Vulkan graphics";
            }
        }

    } // namespace

    Status VulkanGpuProfiler::initialize(u32 frames_in_flight) noexcept {
        if (!m_context.get_adapter().has_query_reset) {
            WG_LOG_WARNING(LOG_RHI_VULKAN, "GPU times are off, because the GPU lacks hostQueryReset");
            return StatusCode::Ok;
        }

        WG_TRY(m_profiler.initialize(frames_in_flight));
        WG_TRY(m_results.try_reserve(MAX_TIMESTAMPS, WG_ALLOC_META("vulkan timestamps")));
        while (!m_results.full()) {
            m_results.emplace_back();
        }

        for (u32 slot = 0; slot < frames_in_flight; ++slot) {
            VkQueryPoolCreateInfo info{};
            info.sType      = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            info.queryType  = VK_QUERY_TYPE_TIMESTAMP;
            info.queryCount = MAX_TIMESTAMPS;
            WG_TRY(m_context.check(
                m_context.get_table()
                    .vkCreateQueryPool(m_context.get_device(), &info, m_context.get_callbacks(), &m_pools[slot]),
                "create a query pool"
            ));
            m_context.get_table().vkResetQueryPool(m_context.get_device(), m_pools[slot], 0, MAX_TIMESTAMPS);
        }

        for (u32 queue = 0; queue < QUEUE_COUNT; ++queue) {
            WG_TRY(add_queue(static_cast<rhi::QueueType>(queue)));
        }

        return StatusCode::Ok;
    }

    void VulkanGpuProfiler::shutdown() noexcept {
        for (VkQueryPool& pool : m_pools) {
            if (pool != VK_NULL_HANDLE) {
                m_context.get_table().vkDestroyQueryPool(m_context.get_device(), pool, m_context.get_callbacks());
                pool = VK_NULL_HANDLE;
            }
        }
    }

    void VulkanGpuProfiler::begin_frame(u32 frame_slot) noexcept {
        m_slot          = frame_slot;
        const u32 count = m_profiler.begin_frame(frame_slot);
        if (count == 0 || m_context.is_lost()) {
            return;
        }

        const VolkDeviceTable& vk     = m_context.get_table();
        const VkResult         result = vk.vkGetQueryPoolResults(
            m_context.get_device(),
            m_pools[frame_slot],
            0,
            count,
            count * sizeof(rhi::backend::GpuTimestamp),
            m_results.data(),
            sizeof(rhi::backend::GpuTimestamp),
            VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT
        );
        if (result >= 0) {
            m_profiler.publish({m_results.data(), count});
        }

        vk.vkResetQueryPool(m_context.get_device(), m_pools[frame_slot], 0, count);
    }

    void VulkanGpuProfiler::begin_region(
        VkCommandBuffer native,
        rhi::QueueType  queue,
        RegionList&     regions,
        StringView      name
    ) noexcept {
        write(native, m_profiler.begin_region(queue, regions, name), VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT);
    }

    void VulkanGpuProfiler::end_region(VkCommandBuffer native, RegionList& regions) noexcept {
        write(native, m_profiler.end_region(regions), VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    }

    Status VulkanGpuProfiler::add_queue(rhi::QueueType queue) noexcept {
        if (m_context.get_adapter().timestamp_bits[static_cast<usize>(queue)] == 0) {
            return StatusCode::Ok;
        }

        const VolkDeviceTable& vk   = m_context.get_table();
        const VkQueryPool      pool = m_pools[0];
        WG_TRY(m_context.run_commands(queue, [&](VkCommandBuffer command_buffer) {
            vk.vkCmdWriteTimestamp2(command_buffer, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, pool, 0);
        }));
        u64 time = 0;
        WG_TRY(m_context.check(
            vk.vkGetQueryPoolResults(
                m_context.get_device(),
                pool,
                0,
                1,
                sizeof(time),
                &time,
                sizeof(time),
                VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT
            ),
            "read a timestamp"
        ));
        vk.vkResetQueryPool(m_context.get_device(), pool, 0, 1);
        m_profiler.add_queue({
            .queue  = queue,
            .name   = get_queue_name(queue),
            .time   = time,
            .period = m_context.get_adapter().properties.limits.timestampPeriod,
        });
        return StatusCode::Ok;
    }

    void VulkanGpuProfiler::write(VkCommandBuffer native, u32 timestamp, VkPipelineStageFlags2 stage) noexcept {
        if (timestamp != rhi::backend::GpuProfiler::NO_TIMESTAMP) {
            m_context.get_table().vkCmdWriteTimestamp2(native, stage, m_pools[m_slot], timestamp);
        }
    }

} // namespace wmoge::rhi_vulkan

#endif
