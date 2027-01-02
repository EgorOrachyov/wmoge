// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/completion.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/platform/clock.hpp>

#include <array>

namespace wmoge::io {

    namespace detail {
        class IoScheduler;
    } // namespace detail

    /** @brief Service order of requests. */
    enum class Priority : u8 {
        High,   ///< Audio and imminent needs. Exempt from the byte rate.
        Normal, ///< Streaming.
        Low,    ///< Prefetching. Uses at most half of the threads.
    };

    inline constexpr usize PRIORITY_COUNT = 3;

    /** @brief Fill the destination completely or fail. It belongs to the request until the completion is polled. */
    struct ReadDesc {
        FileHandle       file;
        u64              offset = 0;
        Span<byte>       destination;
        Priority         priority  = Priority::Normal;
        CompletionQueue* queue     = nullptr; ///< Required. Receives the completion.
        u64              user_data = 0;
    };

    /** @brief Open a file for reading. The path is copied. */
    struct OpenDesc {
        StringView       path;
        Priority         priority  = Priority::Normal;
        CompletionQueue* queue     = nullptr; ///< Required. Receives the completion and the file.
        u64              user_data = 0;
    };

    /**
     * @brief Replace a whole file like FileSystem::write_file. The path is copied and the data borrowed until the
     * completion is polled. Requests for one path run in submission order regardless of priority.
     */
    struct WriteFileDesc {
        StringView       path;
        Span<const byte> data;
        Durability       durability = Durability::Durable;
        Priority         priority   = Priority::Normal;
        CompletionQueue* queue      = nullptr; ///< Required. Receives the completion.
        u64              user_data  = 0;
    };

    struct AsyncIoDesc {
        MemoryDomainId memory_domain = 0; ///< Charged for all storage of the system.
        u32            thread_count  = 4; ///< At least 2.
        u32            max_requests  = 4'096;
        u64            byte_rate     = 0; ///< Bytes per second for Normal and Low together. Zero means unlimited.
    };

    /** @brief Activity of one priority since the last reset. */
    struct PriorityStats {
        u64                request_count = 0; ///< Completed requests.
        u32                queue_depth   = 0; ///< Accepted requests without a completion now.
        platform::Duration latency{};         ///< Sum of the times from submission to completion.
        platform::Duration max_latency{};
    };

    /** @brief Zero when statistics are disabled. */
    struct AsyncIoStats {
        std::array<PriorityStats, PRIORITY_COUNT> priorities{}; ///< Indexed by Priority.
        u64                                       bytes_read         = 0;
        u64                                       bytes_written      = 0;
        f64                                       thread_utilization = 0.0; ///< Busy fraction of the thread time.
    };

    /**
     * @brief Runs prioritized requests on dedicated threads. Nothing is allocated after initialization.
     *
     * Submission validates all descriptors and accepts the whole batch or nothing. It returns InvalidArgument for
     * malformed descriptors, OutOfCapacity without request slots or queue space and Cancelled during shutdown. The
     * requests of a batch must share one completion queue. Handles are written to an empty span or one as long as the
     * batch.
     *
     * @par Thread safety
     * Use from any thread and any kind of work. Initialization and shutdown need exclusive access.
     */
    class AsyncIo {
    public:
        explicit AsyncIo(FileSystem& file_system, MemoryDomainId memory_domain = 0) noexcept
            : m_file_system(file_system),
              m_allocator(memory_domain) {}
        ~AsyncIo() { shutdown(); }

        AsyncIo(const AsyncIo&)            = delete;
        AsyncIo& operator=(const AsyncIo&) = delete;

        /** @brief Reserve all storage and start the threads. The memory domain is fixed by the constructor. */
        WG_ENGINE_API Status initialize(const AsyncIoDesc& desc) noexcept;

        /** @brief Reject new requests, cancel waiting ones and join the threads. Consumers drain their queues first. */
        WG_ENGINE_API void shutdown() noexcept;

        WG_ENGINE_API Status submit(const ReadDesc& request, IoRequestHandle* out_handle = nullptr) noexcept;
        WG_ENGINE_API Status submit(const OpenDesc& request, IoRequestHandle* out_handle = nullptr) noexcept;
        WG_ENGINE_API Status submit(const WriteFileDesc& request, IoRequestHandle* out_handle = nullptr) noexcept;

        WG_ENGINE_API Status submit(Span<const ReadDesc> requests, Span<IoRequestHandle> out_handles = {}) noexcept;
        WG_ENGINE_API Status submit(Span<const OpenDesc> requests, Span<IoRequestHandle> out_handles = {}) noexcept;
        WG_ENGINE_API Status
        submit(Span<const WriteFileDesc> requests, Span<IoRequestHandle> out_handles = {}) noexcept;

        /**
         * @brief Request cancellation. The completion still arrives and may report success, including an opened file.
         * Stale handles are ignored.
         */
        WG_ENGINE_API void cancel(IoRequestHandle request) noexcept;

        /** @brief Cancel every request that reports to the queue. Drain it afterwards. */
        WG_ENGINE_API void cancel_all(const CompletionQueue& queue) noexcept;

        /** @brief Change the order of work that has not started. Stale handles are ignored. */
        WG_ENGINE_API void set_priority(IoRequestHandle request, Priority priority) noexcept;

        [[nodiscard]] WG_ENGINE_API AsyncIoStats get_stats() const noexcept;
        WG_ENGINE_API void reset_stats() noexcept;

    private:
        FileSystem&          m_file_system;
        SystemAllocator      m_allocator;
        detail::IoScheduler* m_scheduler = nullptr;
    };

} // namespace wmoge::io
