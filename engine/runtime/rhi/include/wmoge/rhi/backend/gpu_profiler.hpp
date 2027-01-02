// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/rhi/stats.hpp>

#if WG_RHI_MEASURES_REGIONS

    #include <wmoge/core/containers/array.hpp>
    #include <wmoge/core/containers/fixed_array.hpp>
    #include <wmoge/core/export.hpp>
    #include <wmoge/core/fixed_string.hpp>
    #include <wmoge/core/span.hpp>
    #include <wmoge/core/status.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/core/types.hpp>
    #include <wmoge/rhi/submission.hpp>

    #include <array>
    #include <atomic>

namespace wmoge::rhi::backend {

    enum class GpuApi : u8 {
        Vulkan,
        DirectX12,
        Metal,
    };

    struct GpuTimestamp {
        u64 time         = 0; ///< In ticks of the GPU.
        u64 is_available = 0;
    };

    struct GpuProfilerQueueDesc {
        QueueType  queue = QueueType::Graphics;
        StringView name;
        u64        time   = 0;    ///< A timestamp taken just now, which aligns the GPU and CPU clocks.
        f32        period = 1.0f; ///< Nanoseconds per tick.
    };

    /**
     * @brief Measures regions for Device::get_region_times and turns each into a Tracy zone. Shared by all backends.
     * The backend owns MAX_TIMESTAMPS timestamps per frame slot. It writes and reads them at the indices given here.
     */
    class GpuProfiler {
    public:
        static constexpr u32 MAX_TIMESTAMPS = 8'192; ///< Per frame. Each region has two, further ones are not measured.
        static constexpr u32 NO_TIMESTAMP   = 0xFFFF'FFFF;

        /** @brief Timestamps of one command buffer in recording order. */
        class RegionList {
        private:
            friend class GpuProfiler;

            u32                 m_first   = NO_TIMESTAMP;
            u32                 m_last    = NO_TIMESTAMP;
            u32                 m_skipped = 0; ///< Open regions without a measurement.
            FixedArray<u32, 16> m_open;
        };

        GpuProfiler(Allocator& allocator, GpuApi api) noexcept
            : m_events(allocator),
              m_times(allocator),
              m_api(api) {}

        WG_ENGINE_API Status initialize(u32 frames_in_flight) noexcept;

        /** @brief Regions of queues that were not added are not measured. */
        WG_ENGINE_API void add_queue(const GpuProfilerQueueDesc& desc) noexcept;

        /** @brief Return how many timestamps the slot's earlier frame used. Read, publish and reset them. */
        [[nodiscard]] WG_ENGINE_API u32 begin_frame(u32 frame_slot) noexcept;

        /** @brief Send the times of the slot's earlier frame before recording starts. */
        WG_ENGINE_API void publish(Span<const GpuTimestamp> timestamps) noexcept;

        /** @brief Times of the last published frame in the order of their start, at most MAX_TIMES. */
        [[nodiscard]] Span<const RegionTime> get_times() const noexcept { return m_times.as_span(); }

        /**
         * @brief Return the index of the timestamp to write, or NO_TIMESTAMP.
         * Recording is safe from any thread, with one list per command buffer.
         */
        [[nodiscard]] WG_ENGINE_API u32 begin_region(QueueType queue, RegionList& regions, StringView name) noexcept;
        [[nodiscard]] WG_ENGINE_API u32 end_region(RegionList& regions) noexcept;

        /** @brief Announce the regions of a submitted command buffer in execution order. */
        WG_ENGINE_API void submit(QueueType queue, const RegionList& regions) noexcept;

    private:
        static constexpr u32   MAX_TIMES   = 512;
        static constexpr u32   MAX_FRAMES  = 0x1'0000 / MAX_TIMESTAMPS; ///< Tracy identifies timestamps with 16 bits.
        static constexpr usize QUEUE_COUNT = static_cast<usize>(QueueType::Count);

        struct Event {
            FixedString<63> name; ///< Empty at the end of a region.
            u32             next          = NO_TIMESTAMP;
            u64             connection    = 0; ///< Tracy session that knows the event. Zero for none.
            u8              context       = 0;
            u8              depth         = 0;
            bool            was_submitted = false;
            QueueType       queue         = QueueType::Graphics;
        };

        struct Queue {
            f32  period      = 1.0f;
            u8   context     = 0;
            bool is_measured = false;
        };

        void update_times(Span<const GpuTimestamp> timestamps) noexcept;
        void publish_to_tracy(Span<const GpuTimestamp> timestamps) const noexcept;
        u32 append(RegionList& regions, u32 event) noexcept;

    private:
        Array<Event>                             m_events; ///< MAX_TIMESTAMPS per frame slot.
        Array<RegionTime>                        m_times;
        std::array<std::atomic<u32>, MAX_FRAMES> m_counts{};
        std::array<Queue, QUEUE_COUNT>           m_queues{};
        u32                                      m_slot = 0;
        [[maybe_unused]] GpuApi                  m_api; ///< Only Tracy needs it.
    };

} // namespace wmoge::rhi::backend

#endif
