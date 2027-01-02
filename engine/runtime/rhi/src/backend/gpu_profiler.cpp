// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/rhi/backend/gpu_profiler.hpp>

#if WG_RHI_MEASURES_REGIONS

    #include <wmoge/core/assert.hpp>
    #include <wmoge/core/profile.hpp>
    #include <wmoge/core/try.hpp>

    #if WG_ENABLE_PROFILING
        #include <tracy/TracyC.h>
    #endif

    #include <algorithm>

namespace wmoge::rhi::backend {

    #if WG_ENABLE_PROFILING
    namespace {

        [[nodiscard]] u8 to_tracy(GpuApi api) noexcept {
            switch (api) {
                case GpuApi::DirectX12:
                    return static_cast<u8>(::tracy::GpuContextType::Direct3D12);
                case GpuApi::Metal:
                    return static_cast<u8>(::tracy::GpuContextType::Metal);
                default:
                    return static_cast<u8>(::tracy::GpuContextType::Vulkan);
            }
        }

        [[nodiscard]] u64 get_connection() noexcept {
            return ::tracy::GetProfiler().IsConnected() ? ::tracy::GetProfiler().ConnectionId() : 0;
        }

    } // namespace
    #endif

    Status GpuProfiler::initialize(u32 frames_in_flight) noexcept {
        WG_VERIFY(frames_in_flight <= MAX_FRAMES, "Too many frames in flight to measure");
        WG_TRY(m_events.try_reserve(
            static_cast<usize>(MAX_TIMESTAMPS) * frames_in_flight,
            WG_ALLOC_META("gpu profiler events")
        ));
        while (!m_events.full()) {
            m_events.emplace_back();
        }

        return m_times.try_reserve(MAX_TIMES, WG_ALLOC_META("gpu times"));
    }

    void GpuProfiler::add_queue(const GpuProfilerQueueDesc& desc) noexcept {
        Queue& queue      = m_queues[static_cast<usize>(desc.queue)];
        queue.period      = desc.period;
        queue.is_measured = true;
    #if WG_ENABLE_PROFILING
        const auto context = static_cast<u8>(::tracy::GetGpuCtxCounter().fetch_add(1, std::memory_order_relaxed));
        ___tracy_emit_gpu_new_context_serial({
            .gpuTime = static_cast<i64>(desc.time),
            .period  = desc.period,
            .context = context,
            .flags   = 0,
            .type    = to_tracy(m_api),
        });
        ___tracy_emit_gpu_context_name_serial({
            .context = context,
            .name    = desc.name.data(),
            .len     = static_cast<u16>(desc.name.size()),
        });
        queue.context = context;
    #endif
    }

    u32 GpuProfiler::begin_frame(u32 frame_slot) noexcept {
        m_slot = frame_slot;
        return std::min(m_counts[frame_slot].exchange(0, std::memory_order_relaxed), MAX_TIMESTAMPS);
    }

    void GpuProfiler::publish(Span<const GpuTimestamp> timestamps) noexcept {
        update_times(timestamps);
        publish_to_tracy(timestamps);
    }

    void GpuProfiler::update_times(Span<const GpuTimestamp> timestamps) noexcept {
        m_times.clear();
        const u32 first = m_slot * MAX_TIMESTAMPS;
        u64       starts[MAX_TIMES];
        for (u32 i = 0; i + 1 < timestamps.size() && !m_times.full(); i += 2) {
            const Event& event = m_events[first + i];
            if (!event.was_submitted || timestamps[i].is_available == 0 || timestamps[i + 1].is_available == 0) {
                continue;
            }

            // Command buffers are recorded in any order, so place each region by its start. Most are in order already.
            usize position = m_times.size();
            m_times.push_back({});
            while (position > 0 && starts[position - 1] > timestamps[i].time) {
                starts[position]  = starts[position - 1];
                m_times[position] = m_times[position - 1];
                --position;
            }

            const f32 period  = m_queues[static_cast<usize>(event.queue)].period;
            starts[position]  = timestamps[i].time;
            m_times[position] = {
                .name         = event.name,
                .depth        = event.depth,
                .milliseconds = static_cast<f32>(timestamps[i + 1].time - timestamps[i].time) * period * 1e-6f,
            };
        }
    }

    void GpuProfiler::publish_to_tracy([[maybe_unused]] Span<const GpuTimestamp> timestamps) const noexcept {
    #if WG_ENABLE_PROFILING
        const u64 connection = get_connection();
        const u32 first      = m_slot * MAX_TIMESTAMPS;
        for (u32 i = 0; i < timestamps.size(); ++i) {
            const Event& event = m_events[first + i];
            if (event.connection != 0 && event.connection == connection && timestamps[i].is_available != 0) {
                ___tracy_emit_gpu_time_serial({
                    .gpuTime = static_cast<i64>(timestamps[i].time),
                    .queryId = static_cast<u16>(first + i),
                    .context = event.context,
                });
            }
        }
    #endif
    }

    u32 GpuProfiler::begin_region(QueueType queue, RegionList& regions, StringView name) noexcept {
        const Queue& state = m_queues[static_cast<usize>(queue)];
        if (!state.is_measured || regions.m_open.full() || regions.m_skipped != 0) {
            ++regions.m_skipped;
            return NO_TIMESTAMP;
        }

        // Taking both timestamps at once guarantees that every measured region also ends.
        std::atomic<u32>& count = m_counts[m_slot];
        const u32         index = count.fetch_add(2, std::memory_order_relaxed);
        if (index + 2 > MAX_TIMESTAMPS) {
            count.fetch_sub(2, std::memory_order_relaxed);
            ++regions.m_skipped;
            return NO_TIMESTAMP;
        }

        const u32 event = m_slot * MAX_TIMESTAMPS + index;
        for (u32 i = event; i < event + 2; ++i) {
            m_events[i].name.clear();
            m_events[i].context       = state.context;
            m_events[i].connection    = 0;
            m_events[i].was_submitted = false;
        }

        m_events[event].name.assign(name.empty() ? StringView("unnamed") : name.substr(0, 63));
        m_events[event].queue = queue;
        m_events[event].depth = static_cast<u8>(regions.m_open.size());
        regions.m_open.push_back(event + 1);
        return append(regions, event);
    }

    u32 GpuProfiler::end_region(RegionList& regions) noexcept {
        if (regions.m_skipped != 0) {
            --regions.m_skipped;
            return NO_TIMESTAMP;
        }

        if (regions.m_open.empty()) {
            return NO_TIMESTAMP;
        }

        const u32 event = regions.m_open.back();
        regions.m_open.pop_back();
        return append(regions, event);
    }

    void GpuProfiler::submit([[maybe_unused]] QueueType queue, const RegionList& regions) noexcept {
        for (u32 index = regions.m_first; index != NO_TIMESTAMP; index = m_events[index].next) {
            m_events[index].was_submitted = true;
        }

    #if WG_ENABLE_PROFILING
        const u64 connection = get_connection();
        if (connection == 0) {
            return;
        }

        const u8 context = m_queues[static_cast<usize>(queue)].context;
        for (u32 index = regions.m_first; index != NO_TIMESTAMP; index = m_events[index].next) {
            Event&     event = m_events[index];
            const auto query = static_cast<u16>(index);
            event.connection = connection;
            if (event.name.empty()) {
                ___tracy_emit_gpu_zone_end_serial({.queryId = query, .context = context});
                continue;
            }

            constexpr StringView SOURCE   = "gpu";
            const u64            location = ___tracy_alloc_srcloc_name(
                0,
                SOURCE.data(),
                SOURCE.size(),
                SOURCE.data(),
                SOURCE.size(),
                event.name.data(),
                event.name.size(),
                0
            );
            ___tracy_emit_gpu_zone_begin_alloc_serial({.srcloc = location, .queryId = query, .context = context});
        }
    #endif
    }

    u32 GpuProfiler::append(RegionList& regions, u32 event) noexcept {
        m_events[event].next = NO_TIMESTAMP;
        if (regions.m_last == NO_TIMESTAMP) {
            regions.m_first = event;
        } else {
            m_events[regions.m_last].next = event;
        }

        regions.m_last = event;
        return event % MAX_TIMESTAMPS;
    }

} // namespace wmoge::rhi::backend

#endif
