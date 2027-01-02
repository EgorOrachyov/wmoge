// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "jobs_test_utils.hpp"

#include <wmoge/core/execution_context.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/platform/thread.hpp>

#include <atomic>
#include <cstdlib>
#include <numeric>

namespace wmoge::jobs {
    namespace {

        using test::GraphBuilder;
        using test::Mode;

        class JobSystemTest : public test::JobModeTest {
        protected:
            /** @brief Compile the graph and create one instance. */
            void create(const GraphBuilder& builder) {
                Result<JobGraph> result = compile(m_registry, builder.get());
                ASSERT_TRUE(result);
                m_graph    = std::make_unique<JobGraph>(std::move(result).value());
                m_instance = std::make_unique<JobGraphInstance>(m_allocator);
                ASSERT_TRUE(m_instance->initialize(*m_graph));
            }

            void TearDown() override {
                m_instance.reset();
                m_graph.reset();
                JobModeTest::TearDown();
            }

            std::unique_ptr<JobGraph>         m_graph;
            std::unique_ptr<JobGraphInstance> m_instance;
        };

        INSTANTIATE_TEST_SUITE_P(Modes, JobSystemTest, ::testing::ValuesIn(test::MODES), &test::get_mode_name);

        /** @brief Assigns increasing numbers to finished steps. */
        struct Step {
            std::atomic<u32>* clock  = nullptr;
            u32               time   = 0;
            u64               thread = 0;
        };

        void record_step(JobContext&, void* data) {
            Step& step  = *static_cast<Step*>(data);
            step.time   = ++*step.clock;
            step.thread = platform::get_current_thread_id();
        }

        TEST_P(JobSystemTest, RunsNodesAfterTheirDependencies) {
            ASSERT_TRUE(m_registry.add_single("a"_sid, &record_step));
            ASSERT_TRUE(m_registry.add_single("b"_sid, &record_step));
            ASSERT_TRUE(m_registry.add_main_thread("c"_sid, &record_step));
            ASSERT_TRUE(m_registry.add_single("d"_sid, &record_step));
            GraphBuilder builder;
            builder.add("d", {"b", "c"});
            builder.add("c", {"a"});
            builder.add("b", {"a"});
            builder.add("a");
            create(builder);

            std::atomic<u32> clock{0};
            Step             a{&clock};
            Step             b{&clock};
            Step             c{&clock};
            Step             d{&clock};
            m_instance->bind("a"_sid, &a);
            m_instance->bind("b"_sid, &b);
            m_instance->bind("c"_sid, &c);
            m_instance->bind("d"_sid, &d);
            const u64 main_thread = platform::get_current_thread_id();
            for (u32 i = 0; i < 2'000; ++i) {
                clock = 0;
                m_system.execute(*m_instance);
                ASSERT_EQ(clock.load(), 4u);
                ASSERT_EQ(a.time, 1u);
                ASSERT_EQ(d.time, 4u);
                ASSERT_EQ(c.thread, main_thread);
                ASSERT_EQ(a.thread == main_thread, is_serial());
                ASSERT_EQ(b.thread == main_thread, is_serial());
            }
        }

        struct Numbers {
            std::vector<u32> values;
            u32              count = 0;
            std::atomic<u32> chunks{0};
            u32              slot_count = 0;
        };

        u32 count_numbers(void* data) {
            return static_cast<Numbers*>(data)->count;
        }

        void increment_numbers(JobContext& context, void* data) {
            Numbers&        numbers = *static_cast<Numbers*>(data);
            const ItemRange range   = context.get_range();
            EXPECT_EQ(range.begin, context.get_chunk_index() * 7);
            EXPECT_LE(range.size(), 7u);
            EXPECT_LT(context.get_worker_index(), numbers.slot_count);
            EXPECT_NE(context.get_scratch().try_allocate(1'024), nullptr);
            EXPECT_EQ(context.get_scratch().page_count(), 1u);
#if WG_ENABLE_NON_RETAIL
            EXPECT_FALSE(get_execution_context().allow_heap_allocation);
            EXPECT_FALSE(get_execution_context().allow_blocking_io);
#endif
            for (u32 i = range.begin; i < range.end; ++i) {
                ++numbers.values[i];
            }
            ++numbers.chunks;
        }

        TEST_P(JobSystemTest, SplitsParallelJobsAndReadsTheCountEveryRun) {
            ASSERT_TRUE(m_registry.add_parallel("numbers"_sid, &increment_numbers, {.count = &count_numbers}));
            GraphBuilder builder;
            builder.add("numbers").grain = 7;
            create(builder);

            Numbers numbers;
            numbers.values.resize(1'000);
            numbers.slot_count = m_system.get_worker_slot_count();
            m_instance->bind("numbers"_sid, &numbers);
            for (const u32 count : {1'000u, 0u, 1u, 7u, 8u}) {
                numbers.count  = count;
                numbers.chunks = 0;
                std::fill(numbers.values.begin(), numbers.values.end(), 0);
                m_system.execute(*m_instance);
                EXPECT_EQ(numbers.chunks.load(), (count + 6) / 7);
                EXPECT_EQ(std::accumulate(numbers.values.begin(), numbers.values.end(), 0u), count);
                EXPECT_TRUE(count == 0 || numbers.values[count - 1] == 1);
            }
        }

        bool never_run(void*) {
            return false;
        }

        void fail_test(JobContext&, void*) {
            ADD_FAILURE() << "A skipped job ran";
        }

        TEST_P(JobSystemTest, RunsSuccessorsOfSkippedNodes) {
            ASSERT_TRUE(m_registry.add_single("skipped"_sid, &fail_test, {.should_run = &never_run}));
            ASSERT_TRUE(m_registry.add_parallel(
                "skipped_too"_sid,
                &fail_test,
                {.count = &count_numbers, .should_run = &never_run}
            ));
            ASSERT_TRUE(m_registry.add_single("last"_sid, &record_step));
            GraphBuilder builder;
            builder.add("skipped");
            builder.add("skipped_too", {"skipped"});
            builder.add("last", {"skipped_too"});
            create(builder);

            std::atomic<u32> clock{0};
            Step             last{&clock};
            m_instance->bind("last"_sid, &last);
            m_system.execute(*m_instance);
            EXPECT_EQ(last.time, 1u);
        }

        TEST_P(JobSystemTest, RunsAnEmptyGraph) {
            create(GraphBuilder());
            m_system.execute(*m_instance);
            m_system.execute(*m_instance);
        }

        struct World {
            u32 ticks    = 0;
            u32 finished = 0;
        };

        void begin_tick(JobContext&, void* data) {
            World& world = *static_cast<World*>(data);
            EXPECT_EQ(world.ticks, world.finished);
            ++world.ticks;
        }

        void end_tick(JobContext&, void* data) {
            World& world = *static_cast<World*>(data);
            EXPECT_EQ(world.ticks, world.finished + 1);
            ++world.finished;
        }

        Span<const SubgraphRun> get_runs(void* data) {
            return *static_cast<std::vector<SubgraphRun>*>(data);
        }

        TEST_P(JobSystemTest, RepeatsSubgraphInstancesInSequence) {
            JobRegistry world_registry(m_allocator);
            ASSERT_TRUE(world_registry.initialize());
            ASSERT_TRUE(world_registry.add_single("begin"_sid, &begin_tick));
            ASSERT_TRUE(world_registry.add_single("end"_sid, &end_tick));
            GraphBuilder world_builder("world");
            world_builder.add("begin");
            world_builder.add("end", {"begin"});
            const Result<JobGraph> world_graph = compile(world_registry, world_builder.get());
            ASSERT_TRUE(world_graph);

            constexpr u32                                  WORLD_COUNT = 4;
            std::vector<World>                             worlds(WORLD_COUNT);
            std::vector<std::unique_ptr<JobGraphInstance>> instances;
            std::vector<SubgraphRun>                       runs;
            for (u32 i = 0; i < WORLD_COUNT; ++i) {
                instances.push_back(std::make_unique<JobGraphInstance>(m_allocator));
                ASSERT_TRUE(instances[i]->initialize(world_graph.value()));
                instances[i]->bind("begin"_sid, &worlds[i]);
                instances[i]->bind("end"_sid, &worlds[i]);
                runs.push_back({.instance = instances[i].get(), .repeat_count = i});
            }

            ASSERT_TRUE(m_registry.add_subgraph("simulate"_sid, &get_runs));
            ASSERT_TRUE(m_registry.add_single("after"_sid, &record_step));
            GraphBuilder builder;
            builder.add("simulate");
            builder.add("after", {"simulate"});
            create(builder);
            std::atomic<u32> clock{0};
            Step             after{&clock};
            m_instance->bind("simulate"_sid, &runs);
            m_instance->bind("after"_sid, &after);
            constexpr u32 FRAME_COUNT = 500;
            for (u32 frame = 1; frame <= FRAME_COUNT; ++frame) {
                m_system.execute(*m_instance);
                for (u32 i = 0; i < WORLD_COUNT; ++i) {
                    ASSERT_EQ(worlds[i].finished, frame * i);
                }
            }

            runs.clear();
            m_system.execute(*m_instance);
            EXPECT_EQ(after.time, FRAME_COUNT + 1);
        }

        /** @brief Signals tokens from its own thread, or from the start function. */
        struct Signaler {
            std::atomic<bool> has_token{false};
            CompletionToken   token;
            std::atomic<u32>  signaled{0};
            u32               rounds           = 0;
            bool              signal_at_once   = false;
            u32               seen_by_follower = 0;
        };

        void start_external(JobContext&, CompletionToken token, void* data) {
            Signaler& signaler = *static_cast<Signaler*>(data);
            if (signaler.signal_at_once) {
                ++signaler.signaled;
                token.signal();
                return;
            }

            signaler.token = token;
            signaler.has_token.store(true);
        }

        void run_signaler(void* data) {
            Signaler& signaler = *static_cast<Signaler*>(data);
            for (u32 i = 0; i < signaler.rounds; ++i) {
                while (!signaler.has_token.exchange(false)) {
                }
                ++signaler.signaled;
                signaler.token.signal();
            }
        }

        void follow_external(JobContext&, void* data) {
            Signaler& signaler        = *static_cast<Signaler*>(data);
            signaler.seen_by_follower = signaler.signaled.load();
        }

        TEST_P(JobSystemTest, WaitsForExternalCompletion) {
            ASSERT_TRUE(m_registry.add_external("external"_sid, &start_external));
            ASSERT_TRUE(m_registry.add_single("follower"_sid, &follow_external));
            GraphBuilder builder;
            builder.add("external");
            builder.add("follower", {"external"});
            create(builder);

            Signaler signaler;
            signaler.rounds = 1'000;
            m_instance->bind("external"_sid, &signaler);
            m_instance->bind("follower"_sid, &signaler);
            platform::Thread thread;
            ASSERT_TRUE(thread.start({.name = "signaler", .function = &run_signaler, .context = &signaler}));
            for (u32 i = 1; i <= signaler.rounds; ++i) {
                m_system.execute(*m_instance);
                EXPECT_EQ(signaler.seen_by_follower, i);
            }
            thread.join();

            signaler.signal_at_once = true;
            m_system.execute(*m_instance);
            EXPECT_EQ(signaler.seen_by_follower, signaler.rounds + 1);
        }

        struct Search {
            u32              count = 0;
            std::vector<u64> partial;
            u64              result = 0;
        };

        u32 count_search(void* data) {
            return static_cast<Search*>(data)->count;
        }

        void search_chunk(JobContext& context, void* data) {
            u64 hash = context.get_range().begin;
            for (u32 i = context.get_range().begin; i < context.get_range().end; ++i) {
                hash = (hash ^ i) * 1099511628211ull;
            }
            static_cast<Search*>(data)->partial[context.get_chunk_index()] = hash;
        }

        void merge_search(JobContext&, void* data) {
            Search& search = *static_cast<Search*>(data);
            search.result  = 0;
            for (const u64 partial : search.partial) {
                search.result = search.result * 31 + partial;
            }
        }

        TEST_P(JobSystemTest, MatchesTheReferenceResult) {
            ASSERT_TRUE(m_registry.add_parallel("search"_sid, &search_chunk, {.count = &count_search, .grain = 16}));
            ASSERT_TRUE(m_registry.add_single("merge"_sid, &merge_search));
            GraphBuilder builder;
            builder.add("search");
            builder.add("merge", {"search"});
            create(builder);

            Search search{.count = 10'000, .partial = std::vector<u64>(625)};
            m_instance->bind("search"_sid, &search);
            m_instance->bind("merge"_sid, &search);
            u64 expected = 0;
            for (u32 begin = 0; begin < search.count; begin += 16) {
                u64 hash = begin;
                for (u32 i = begin; i < begin + 16; ++i) {
                    hash = (hash ^ i) * 1099511628211ull;
                }
                expected = expected * 31 + hash;
            }

            for (u32 i = 0; i < 200; ++i) {
                m_system.execute(*m_instance);
                ASSERT_EQ(search.result, expected);
            }
        }

        TEST_P(JobSystemTest, AllocatesNothingWhileRunning) {
            ASSERT_TRUE(m_registry.add_parallel("search"_sid, &search_chunk, {.count = &count_search, .grain = 16}));
            GraphBuilder builder;
            builder.add("search");
            create(builder);
            Search search{.count = 1'600, .partial = std::vector<u64>(100)};
            m_instance->bind("search"_sid, &search);
            CompletionQueue queue;
            ASSERT_TRUE(queue.initialize({m_allocator, 4}));

            const u64 sequence = memory::get_allocation_sequence();
            for (u32 i = 0; i < 100; ++i) {
                ASSERT_TRUE(m_system.submit({
                    .function = &search_chunk,
                    .data     = &search,
                    .count    = 32,
                    .grain    = 16,
                    .queue    = &queue,
                }));
                queue.drain([](const Completion&) {});
                m_system.execute(*m_instance);
            }
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
        }

#if WG_ENABLE_STATS
        TEST_P(JobSystemTest, ReportsStatistics) {
            ASSERT_TRUE(m_registry.add_parallel("search"_sid, &search_chunk, {.count = &count_search, .grain = 16}));
            GraphBuilder builder;
            builder.add("search");
            create(builder);
            Search search{.count = 160'000, .partial = std::vector<u64>(10'000)};
            m_instance->bind("search"_sid, &search);
            m_system.reset_stats();
            m_system.execute(*m_instance);

            const JobSystemStats stats = m_system.get_stats();
            const WorkStats&     work  = is_serial() ? stats.main_thread : stats.frame;
            EXPECT_EQ(work.job_count, 1u);
            EXPECT_EQ(work.chunk_count, 10'001u); // Includes reading the item count.
            EXPECT_EQ(work.queue_depth, 0u);
            EXPECT_EQ(work.max_queue_depth, 1u);
            EXPECT_GT(work.run_time.count(), 0);
            EXPECT_EQ(stats.frame_utilization > 0.0, !is_serial());
            EXPECT_EQ(m_instance->get_node_stats("search"_sid).run_time, work.run_time);
        }
#endif

        class JobSystemSetupTest : public test::JobsTest {};

        TEST_F(JobSystemSetupTest, ValidatesTheDescription) {
            JobSystem system;
            EXPECT_EQ(system.initialize({.max_tasks = 0}), StatusCode::InvalidArgument);
            EXPECT_EQ(system.initialize({.scratch_page_size = 100}), StatusCode::InvalidArgument);
            EXPECT_EQ(
                system.initialize({.frame_worker_count = 0, .background_worker_count = 1}),
                StatusCode::InvalidArgument
            );
            EXPECT_EQ(system.initialize({.background_worker_count = 0}), StatusCode::InvalidArgument);
            ASSERT_TRUE(system.initialize({}));
            EXPECT_GE(system.get_worker_slot_count(), 3u);
            system.shutdown();
            system.shutdown();
            ASSERT_TRUE(system.initialize({.worker_mode = WorkerMode::Shared, .background_worker_count = 0}));
        }

        TEST_F(JobSystemSetupTest, RunsAsAService) {
            di::ServiceRegistry registry(m_allocator);
            ASSERT_TRUE(registry.initialize({}));
            register_services(registry, {.frame_worker_count = 2, .background_worker_count = 1});
            registry.require<JobSystem>();
            di::ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(registry));
            di::ServiceLifecycle lifecycle(m_allocator);
            ASSERT_TRUE(lifecycle.initialize(registry, container));
            EXPECT_EQ(container.get<JobSystem>().get_worker_slot_count(), 4u);
        }

        void signal_twice(JobContext&, CompletionToken token, void*) {
            token.signal();
            token.signal();
        }

        void keep_token(JobContext&, CompletionToken token, void* data) {
            CompletionToken& first = *static_cast<CompletionToken*>(data);
            token.signal();
            first = token;
        }

        void fail_frame_job(JobContext& context, void*) {
            context.fail(StatusCode::InvalidArgument);
        }

        /** @brief Run one job in serial mode, optionally signaling its stale token afterwards. */
        void run_one_job(bool is_external, ExternalFunction external, bool signal_again) {
            SystemAllocator allocator;
            JobSystem       system;
            JobRegistry     registry(allocator);
            static_cast<void>(system.initialize({.frame_worker_count = 0, .background_worker_count = 0}));
            static_cast<void>(registry.initialize());
            static_cast<void>(
                is_external ? registry.add_external("job"_sid, external)
                            : registry.add_single("job"_sid, &fail_frame_job)
            );
            GraphBuilder builder;
            builder.add("job");
            const Result<JobGraph> graph = compile(registry, builder.get());
            JobGraphInstance       instance(allocator);
            static_cast<void>(instance.initialize(graph.value()));
            CompletionToken token;
            instance.bind("job"_sid, &token);
            system.execute(instance);
            if (signal_again) {
                token.signal();
            }
        }

        TEST(JobSystemDeathTest, RejectsMisuseInEveryBuild) {
            run_one_job(true, &keep_token, false);
            EXPECT_EXIT(run_one_job(true, &signal_twice, false), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(run_one_job(true, &keep_token, true), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(run_one_job(false, nullptr, false), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

    } // namespace
} // namespace wmoge::jobs
