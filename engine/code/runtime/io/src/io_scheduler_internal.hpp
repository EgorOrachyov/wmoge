// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "file_table_internal.hpp"
#include "native_file_internal.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/containers/pool.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/completion.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/thread.hpp>

#include <array>
#include <condition_variable>
#include <mutex>

namespace wmoge::io::detail {

    /** @brief Upper bound of one disk operation, after which more urgent work gets its turn. */
    inline constexpr usize READ_CHUNK_SIZE = 1'024 * 1'024;

    /** @brief Consecutive chunks of higher priority before one waiting chunk of a lower priority runs. */
    inline constexpr u32 STARVATION_LIMIT = 16;

    enum class Operation : u8 {
        Read,
        Open,
        Write,
    };

    /** @brief One accepted request. The scheduler mutex protects everything except the data of claimed work. */
    struct RequestState {
        RequestState* previous = nullptr;
        RequestState* next     = nullptr;

        IoRequestHandle  handle;
        CompletionQueue* queue     = nullptr;
        u64              user_data = 0;
        u64              sequence  = 0; ///< Submission order.
        Operation        operation = Operation::Read;
        Priority         priority  = Priority::Normal;
        bool             is_queued = false; ///< Linked into the queue of its priority.
        u32              active    = 0;     ///< Threads working on the request.
        Status           status;            ///< First failure.
        FileHandle       opened_file;
        u64              byte_count = 0;
#if WG_ENABLE_STATS
        platform::TimePoint submit_time{};
#endif

        FileState* file        = nullptr; ///< Source of a read.
        u64        offset      = 0;
        byte*      destination = nullptr;
        u64        size        = 0; ///< Bytes to read or write.
        u64        claimed     = 0; ///< Bytes of a read handed to threads.

        const byte*                data       = nullptr; ///< Contents of a replacement.
        Durability                 durability = Durability::Durable;
        Location                   location; ///< Views borrow the path below.
        u64                        path_key      = 0;
        RequestState*              path_previous = nullptr; ///< Earlier replacement of the same path.
        RequestState*              path_next     = nullptr;
        FixedString<MAX_PATH_SIZE> path;
    };

    /** @brief Intrusive list ordered by submission. */
    class RequestList {
    public:
        [[nodiscard]] RequestState* front() const noexcept { return m_first; }
        [[nodiscard]] bool empty() const noexcept { return !m_first; }

        void insert(RequestState& request) noexcept;
        void remove(RequestState& request) noexcept;

    private:
        RequestState* m_first = nullptr;
        RequestState* m_last  = nullptr;
    };

    /** @brief Permission to run one operation or one chunk of a read. */
    struct Claim {
        RequestState*       request  = nullptr;
        Priority            priority = Priority::Normal;
        u64                 offset   = 0; ///< Within the request.
        usize               size     = 0;
        platform::TimePoint start{};
    };

    struct IoThread {
        IoScheduler*       scheduler = nullptr;
        native::ReadWaiter waiter;
        platform::Thread   thread;
    };

    class IoScheduler {
    public:
        IoScheduler(FileTable& files, SystemAllocator& allocator) noexcept
            : m_files(files),
              m_allocator(allocator),
              m_last_writes(allocator) {}
        ~IoScheduler();

        IoScheduler(const IoScheduler&)            = delete;
        IoScheduler& operator=(const IoScheduler&) = delete;

        Status initialize(const AsyncIoDesc& desc) noexcept;

        template<typename Desc>
        Status submit(Span<const Desc> descs, Span<IoRequestHandle> out_handles) noexcept;

        void cancel(IoRequestHandle handle) noexcept;
        void cancel_all(const CompletionQueue* queue) noexcept;
        void set_priority(IoRequestHandle handle, Priority priority) noexcept;

        [[nodiscard]] AsyncIoStats get_stats() const noexcept;
        void reset_stats() noexcept;

    private:
        /** @brief Waiting work of one priority. Replacements have their own limit and thus their own list. */
        struct Level {
            RequestList reads;
            RequestList writes;
            u32         passed_over = 0; ///< Chunks of higher priority taken while this level could run.
        };

        Status prepare(const ReadDesc& desc, RequestState& request) noexcept;
        Status prepare(const OpenDesc& desc, RequestState& request) noexcept;
        Status prepare(const WriteFileDesc& desc, RequestState& request) noexcept;
        Status prepare_path(StringView path, PathUse use, RequestState& request) noexcept;
        void release_resources(RequestState& request) noexcept;

        void enqueue(RequestState& request) noexcept;
        void dequeue(RequestState& request) noexcept;
        void start_write_order(RequestState& request) noexcept;
        void finish_write_order(RequestState& request) noexcept;
        void cancel_waiting(RequestState& request) noexcept;

        static void run_thread(void* context) noexcept;
        void run(IoThread& thread) noexcept;
        void execute(const Claim& claim, const native::ReadWaiter& waiter, std::unique_lock<std::mutex>& lock) noexcept;
        void complete(RequestState& request, std::unique_lock<std::mutex>& lock) noexcept;

        [[nodiscard]] RequestState* find_work(const Level& level, Priority priority) const noexcept;
        [[nodiscard]] bool try_select(RequestState*& out_request) noexcept;
        [[nodiscard]] bool try_claim(Claim& out_claim) noexcept;
        [[nodiscard]] bool has_work() const noexcept;

        [[nodiscard]] bool is_rate_exceeded() const noexcept { return m_byte_rate != 0 && m_byte_budget <= 0.0; }
        [[nodiscard]] bool is_waiting_for_budget() const noexcept;
        void refill_budget() noexcept;
        void charge_budget(Priority priority, u64 size) noexcept;
        [[nodiscard]] platform::Duration get_budget_delay() const noexcept;

        [[nodiscard]] Level& get_level(Priority priority) noexcept { return m_levels[static_cast<usize>(priority)]; }

    private:
        FileTable&       m_files;
        SystemAllocator& m_allocator;
        PageAllocator    m_pages;
        IoThread*        m_threads             = nullptr;
        u32              m_thread_count        = 0;
        u32              m_constructed_threads = 0;
        u32              m_max_requests        = 0;

        mutable std::mutex                      m_mutex; ///< Never held during disk operations.
        std::condition_variable                 m_wake;
        Optional<Pool<RequestState, IoRequest>> m_requests;
        HashMap<u64, RequestState*>             m_last_writes; ///< Newest replacement of each path.
        std::array<Level, PRIORITY_COUNT>       m_levels;
        RequestList                             m_cancelled; ///< Waiting for a thread to publish them.
        u64                                     m_next_sequence = 0;
        u32                                     m_sleeping      = 0;
        u32                                     m_active_writes = 0;
        u32                                     m_active_low    = 0;
        bool                                    m_is_accepting  = false;
        bool                                    m_is_stopping   = false;

        u64                 m_byte_rate   = 0;
        f64                 m_byte_budget = 0.0; ///< Negative after a large request.
        platform::TimePoint m_budget_time{};

#if WG_ENABLE_STATS
        AsyncIoStats        m_stats;
        platform::Duration  m_busy_time{};
        platform::TimePoint m_stats_start{};
#endif
    };

} // namespace wmoge::io::detail
