// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "jobs_test_utils.hpp"

#include <wmoge/core/execution_context.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

namespace wmoge::jobs {
    namespace {

        using test::GraphBuilder;

        class TaskTest : public test::JobModeTest {
        protected:
            void SetUp() override {
                JobModeTest::SetUp();
                ASSERT_TRUE(m_queue->initialize({m_allocator, 64}));
            }

            void TearDown() override {
                m_queue->drain([](const Completion&) {});
                m_queue.reset();
                JobModeTest::TearDown();
            }

            [[nodiscard]] Completion wait() {
                Completion completion;
                EXPECT_TRUE(m_queue->wait(std::chrono::seconds(30)));
                EXPECT_EQ(m_queue->poll({&completion, 1}), 1u);
                return completion;
            }

            std::unique_ptr<CompletionQueue> m_queue = std::make_unique<CompletionQueue>();
        };

        INSTANTIATE_TEST_SUITE_P(Modes, TaskTest, ::testing::ValuesIn(test::MODES), &test::get_mode_name);

        void count_items(JobContext& context, void* data) {
#if WG_ENABLE_NON_RETAIL
            EXPECT_TRUE(get_execution_context().allow_heap_allocation);
            EXPECT_FALSE(get_execution_context().allow_blocking_io);
#endif
            *static_cast<std::atomic<u32>*>(data) += context.get_range().size();
        }

        TEST_P(TaskTest, CompletesOncePerTask) {
            std::atomic<u32>          items{0};
            const TaskDesc            once{.function = &count_items, .data = &items, .queue = m_queue.get()};
            TaskDesc                  chunked = once;
            TaskDesc                  empty   = once;
            std::array<TaskHandle, 3> handles;
            chunked.count     = 100;
            chunked.grain     = 7;
            chunked.user_data = 1;
            empty.grain       = 7;
            empty.user_data   = 2;
            const std::array tasks{once, chunked, empty};
            ASSERT_TRUE(m_system.submit(tasks, handles));

            std::array<bool, 3> is_done{};
            for (u32 i = 0; i < 3; ++i) {
                const Completion completion = wait();
                ASSERT_LT(completion.user_data, 3u);
                EXPECT_FALSE(std::exchange(is_done[completion.user_data], true));
                EXPECT_EQ(completion.task, handles[completion.user_data]);
                EXPECT_TRUE(completion.status);
                m_system.cancel(completion.task);
            }
            EXPECT_EQ(items.load(), 101u);
        }

        void fail_at_ten(JobContext& context, void* data) {
            std::atomic<u32>& chunks = *static_cast<std::atomic<u32>*>(data);
            if (++chunks == 10) {
                context.fail(StatusCode::Overflow);
                context.fail(StatusCode::OutOfMemory);
            }
        }

        TEST_P(TaskTest, ReportsTheFirstFailureAndSkipsRemainingChunks) {
            std::atomic<u32> chunks{0};
            ASSERT_TRUE(m_system.submit({
                .function = &fail_at_ten,
                .data     = &chunks,
                .count    = 1'000'000,
                .grain    = 1,
                .queue    = m_queue.get(),
            }));
            EXPECT_EQ(wait().status, StatusCode::Overflow);
            EXPECT_LT(chunks.load(), 1'000'000u);
        }

        TEST_P(TaskTest, RejectsInvalidAndExcessiveBatches) {
            std::atomic<u32> items{0};
            const TaskDesc   valid{.function = &count_items, .data = &items, .queue = m_queue.get()};
            CompletionQueue  other;
            ASSERT_TRUE(other.initialize({m_allocator, 1}));

            TaskDesc invalid = valid;
            invalid.function = nullptr;
            EXPECT_EQ(m_system.submit(invalid), StatusCode::InvalidArgument);
            invalid       = valid;
            invalid.count = 1;
            EXPECT_EQ(m_system.submit(invalid), StatusCode::InvalidArgument);
            invalid       = valid;
            invalid.queue = nullptr;
            EXPECT_EQ(m_system.submit(invalid), StatusCode::InvalidArgument);
            invalid.queue = &other;
            const std::array mixed{valid, invalid};
            EXPECT_EQ(m_system.submit(mixed), StatusCode::InvalidArgument);

            const std::array large{invalid, invalid};
            EXPECT_EQ(m_system.submit(large), StatusCode::OutOfCapacity);
            EXPECT_EQ(items.load(), 0u);
            ASSERT_TRUE(m_system.submit(invalid));
            other.drain([](const Completion&) {});
            EXPECT_EQ(items.load(), 1u);
        }

        TEST(TaskPoolTest, RejectsTasksWithoutAFreeSlot) {
            SystemAllocator  allocator;
            JobSystem        system;
            CompletionQueue  queue;
            std::atomic<u32> items{0};
            ASSERT_TRUE(queue.initialize({allocator, 8}));
            ASSERT_TRUE(system.initialize({.frame_worker_count = 0, .background_worker_count = 0, .max_tasks = 2}));
            const TaskDesc   task{.function = &count_items, .data = &items, .queue = &queue};
            const std::array tasks{task, task, task};
            EXPECT_EQ(system.submit(tasks), StatusCode::OutOfCapacity);
            EXPECT_TRUE(system.submit(Span<const TaskDesc>(tasks).first(2)));
            queue.drain([](const Completion&) {});
            EXPECT_EQ(items.load(), 2u);
        }

        struct Chain {
            JobSystem*       system = nullptr;
            CompletionQueue* queue  = nullptr;
            std::atomic<u32> depth{0};
            std::atomic<u32> remaining{0};
            bool             is_serial = false;
        };

        void submit_next(JobContext&, void* data) {
            Chain& chain = *static_cast<Chain*>(data);
            EXPECT_TRUE(!chain.is_serial || chain.depth.load() == 0);
            ++chain.depth;
            if (chain.remaining.fetch_sub(1) > 1) {
                EXPECT_TRUE(chain.system->submit({.function = &submit_next, .data = data, .queue = chain.queue}));
            }
            --chain.depth;
        }

        TEST_P(TaskTest, SubmitsFromTasksWithoutRecursion) {
            Chain chain;
            chain.system    = &m_system;
            chain.queue     = m_queue.get();
            chain.remaining = 50;
            chain.is_serial = is_serial();
            ASSERT_TRUE(m_system.submit({.function = &submit_next, .data = &chain, .queue = m_queue.get()}));
            for (u32 i = 0; i < 50; ++i) {
                EXPECT_TRUE(wait().status);
            }
            EXPECT_EQ(chain.remaining.load(), 0u);
        }

        TEST_P(TaskTest, SubmitsFromFrameJobs) {
            Chain chain;
            chain.system    = &m_system;
            chain.queue     = m_queue.get();
            chain.remaining = 10;
            chain.is_serial = is_serial();
            ASSERT_TRUE(m_registry.add_single("submit"_sid, &submit_next));
            GraphBuilder builder;
            builder.add("submit");
            const Result<JobGraph> graph = compile(m_registry, builder.get());
            ASSERT_TRUE(graph);
            JobGraphInstance instance(m_allocator);
            ASSERT_TRUE(instance.initialize(graph.value()));
            instance.bind("submit"_sid, &chain);
            m_system.execute(instance);
            for (u32 i = 0; i < 9; ++i) {
                EXPECT_TRUE(wait().status);
            }
        }

        /** @brief Holds workers inside tasks until released. */
        struct Gate {
            std::atomic<u32>  entered{0};
            std::atomic<bool> is_open{false};
        };

        void wait_at_gate(JobContext&, void* data) {
            Gate& gate = *static_cast<Gate*>(data);
            ++gate.entered;
            while (!gate.is_open.load()) {
                std::this_thread::yield();
            }
        }

        void wait_for_cancellation(JobContext& context, void* data) {
            ++static_cast<Gate*>(data)->entered;
            while (!context.is_cancelled()) {
                std::this_thread::yield();
            }
        }

        class ParallelTaskTest : public test::JobsTest {
        protected:
            void start(WorkerMode mode, u32 frame_count, u32 background_count) {
                ASSERT_TRUE(m_system.initialize({
                    .worker_mode             = mode,
                    .frame_worker_count      = frame_count,
                    .background_worker_count = background_count,
                }));
                ASSERT_TRUE(m_queue->initialize({m_allocator, 512}));
            }

            void TearDown() override {
                m_gate.is_open = true;
                m_queue->drain([](const Completion&) {});
                m_queue.reset();
                m_system.shutdown();
                JobsTest::TearDown();
            }

            void wait_until_entered(u32 count) {
                while (m_gate.entered.load() != count) {
                    std::this_thread::yield();
                }
            }

            JobSystem                        m_system;
            std::unique_ptr<CompletionQueue> m_queue = std::make_unique<CompletionQueue>();
            Gate                             m_gate;
        };

        TEST_F(ParallelTaskTest, CancelsWaitingAndRunningTasks) {
            start(WorkerMode::Dedicated, 1, 1);
            TaskHandle       running;
            TaskHandle       waiting;
            std::atomic<u32> items{0};
            ASSERT_TRUE(m_system.submit(
                {.function = &wait_for_cancellation, .data = &m_gate, .queue = m_queue.get(), .user_data = 1},
                &running
            ));
            ASSERT_TRUE(m_system.submit(
                {.function = &count_items, .data = &items, .queue = m_queue.get(), .user_data = 2},
                &waiting
            ));
            wait_until_entered(1);
            m_system.cancel(waiting);
            m_system.cancel(running);
            u32 cancelled = 0;
            m_queue->drain([&cancelled](const Completion& completion) {
                EXPECT_EQ(completion.status, StatusCode::Cancelled);
                ++cancelled;
            });
            EXPECT_EQ(cancelled, 2u);
            EXPECT_EQ(items.load(), 0u);
        }

        void add_one(JobContext&, void* data) {
            ++*static_cast<std::atomic<u32>*>(data);
        }

        TEST_F(ParallelTaskTest, KeepsFrameWorkersFreeInDedicatedMode) {
            start(WorkerMode::Dedicated, 1, 2);
            const TaskDesc   task{.function = &wait_at_gate, .data = &m_gate, .queue = m_queue.get()};
            const std::array tasks{task, task, task, task};
            ASSERT_TRUE(m_system.submit(tasks));
            wait_until_entered(2);

            JobRegistry registry(m_allocator);
            ASSERT_TRUE(registry.initialize());
            ASSERT_TRUE(registry.add_single("job"_sid, &add_one));
            GraphBuilder builder;
            builder.add("job");
            const Result<JobGraph> graph = compile(registry, builder.get());
            ASSERT_TRUE(graph);
            JobGraphInstance instance(m_allocator);
            ASSERT_TRUE(instance.initialize(graph.value()));
            std::atomic<u32> count{0};
            instance.bind("job"_sid, &count);
            m_system.execute(instance);
            EXPECT_EQ(count.load(), 1u);
            EXPECT_EQ(m_gate.entered.load(), 2u);
        }

        struct Trace {
            std::vector<char> order;
        };

        struct TraceEntry {
            Trace* trace = nullptr;
            char   name  = 0;
        };

        void append_priority(JobContext&, void* data) {
            const TraceEntry& entry = *static_cast<TraceEntry*>(data);
            entry.trace->order.push_back(entry.name);
        }

        TEST_F(ParallelTaskTest, OrdersByPriorityWithoutStarvation) {
            // One worker makes the order observable and the trace free of races.
            start(WorkerMode::Dedicated, 1, 1);
            Trace trace;
            trace.order.reserve(512);
            TraceEntry high{&trace, 'h'};
            TraceEntry normal{&trace, 'n'};
            TraceEntry low{&trace, 'l'};
            ASSERT_TRUE(m_system.submit({.function = &wait_at_gate, .data = &m_gate, .queue = m_queue.get()}));
            wait_until_entered(1);
            const auto submit = [this](TraceEntry& entry, Priority priority, u32 count) {
                ASSERT_TRUE(m_system.submit({
                    .function = &append_priority,
                    .data     = &entry,
                    .count    = count,
                    .grain    = 1,
                    .priority = priority,
                    .queue    = m_queue.get(),
                }));
            };
            submit(low, Priority::Low, 3);
            submit(normal, Priority::Normal, 3);
            submit(high, Priority::High, 150);
            m_gate.is_open = true;
            m_queue->drain([](const Completion&) {});

            ASSERT_EQ(trace.order.size(), 156u);
            EXPECT_EQ(trace.order.front(), 'h');
            const auto find = [&trace](char name) {
                return std::find(trace.order.begin(), trace.order.end(), name) - trace.order.begin();
            };
            // The gate task also counts as one chunk.
            EXPECT_GE(find('n'), 60);
            EXPECT_LE(find('n'), 66);
            EXPECT_GE(find('l'), 60);
            EXPECT_LE(find('l'), 66);
            EXPECT_EQ(trace.order.back(), 'l');
        }

        struct LateSubmission {
            Gate              gate;
            JobSystem*        system = nullptr;
            CompletionQueue*  queue  = nullptr;
            std::atomic<bool> was_rejected{false};
        };

        void submit_until_rejected(JobContext&, void* data) {
            LateSubmission& late = *static_cast<LateSubmission*>(data);
            ++late.gate.entered;
            while (true) {
                const Status status = late.system->submit({
                    .function = [](JobContext&, void*) {},
                    .queue    = late.queue,
                });
                if (status == StatusCode::Cancelled) {
                    late.was_rejected = true;
                    return;
                }
                std::this_thread::yield();
            }
        }

        TEST_F(ParallelTaskTest, ShutdownFinishesActiveTasksAndRejectsNewOnes) {
            start(WorkerMode::Dedicated, 1, 1);
            LateSubmission late;
            late.system = &m_system;
            late.queue  = m_queue.get();
            ASSERT_TRUE(m_system.submit({.function = &submit_until_rejected, .data = &late, .queue = m_queue.get()}));
            while (late.gate.entered.load() == 0) {
                std::this_thread::yield();
            }
            m_system.shutdown();
            EXPECT_TRUE(late.was_rejected.load());
        }

        TEST_F(ParallelTaskTest, SurvivesConcurrentSubmissionAndCancellation) {
            start(WorkerMode::Shared, 2, 2);
            constexpr u32            THREAD_COUNT = 4;
            constexpr u32            TASK_COUNT   = 5'000;
            std::atomic<u32>         items{0};
            std::vector<std::thread> threads;
            for (u32 i = 0; i < THREAD_COUNT; ++i) {
                threads.emplace_back([this, &items] {
                    for (u32 task = 0; task < TASK_COUNT;) {
                        TaskHandle   handle;
                        const Status status = m_system.submit(
                            {
                                .function = &count_items,
                                .data     = &items,
                                .count    = 8,
                                .grain    = 1,
                                .priority = static_cast<Priority>(task % 3),
                                .queue    = m_queue.get(),
                            },
                            &handle
                        );
                        if (!status) {
                            std::this_thread::yield();
                            continue;
                        }
                        if (++task % 5 == 0) {
                            m_system.cancel(handle);
                        }
                    }
                });
            }

            u32 completed = 0;
            u32 succeeded = 0;
            while (completed < THREAD_COUNT * TASK_COUNT) {
                std::array<Completion, 32> completions;
                const usize                count = m_queue->poll(completions);
                for (usize i = 0; i < count; ++i) {
                    ++completed;
                    succeeded += completions[i].status.is_ok();
                }
            }
            for (std::thread& thread : threads) {
                thread.join();
            }
            EXPECT_GE(items.load(), succeeded * 8);
            EXPECT_GE(succeeded, THREAD_COUNT * TASK_COUNT / 5 * 4);
        }

    } // namespace
} // namespace wmoge::jobs
