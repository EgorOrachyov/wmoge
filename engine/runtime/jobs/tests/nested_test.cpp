// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "jobs_test_utils.hpp"

#include <wmoge/jobs/nested.hpp>

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace wmoge::jobs {
    namespace {

        using test::GraphBuilder;

        /** @brief Adds jobs until a binary tree of the given depth has run. */
        struct Tree {
            NestedJobGroup*  group = nullptr;
            std::atomic<u32> count{0};
            u32              limit = 0;
        };

        void grow_tree(JobContext& context, void* data) {
            Tree& tree = *static_cast<Tree*>(data);
            // Scratch of the owner must survive jobs that reset their own.
            std::memset(context.get_scratch().allocate(4'096), 0xff, 4'096);
            for (u32 i = 0; i < 2; ++i) {
                if (tree.count.fetch_add(1) < tree.limit) {
                    EXPECT_TRUE(tree.group->add(&grow_tree, data));
                }
            }
        }

        struct Owner {
            std::atomic<u32> trees{0};
        };

        u32 count_owners(void*) {
            return 8;
        }

        void run_tree(JobContext& context, void* data) {
            Owner&     owner  = *static_cast<Owner*>(data);
            auto*      marker = static_cast<u8*>(context.get_scratch().allocate(1'024));
            const auto value  = static_cast<u8>(context.get_chunk_index() + 1);
            std::memset(marker, value, 1'024);

            NestedJobGroup group(context);
            EXPECT_TRUE(group.initialize(128));
            Tree tree;
            tree.group = &group;
            tree.limit = 100;
            for (u32 round = 1; round <= 2; ++round) {
                tree.count = 0;
                EXPECT_TRUE(group.add(&grow_tree, &tree));
                group.wait();
                EXPECT_GE(tree.count.load(), tree.limit);
            }
            group.wait();

            for (u32 i = 0; i < 1'024; ++i) {
                EXPECT_EQ(marker[i], value);
            }
            ++owner.trees;
        }

        class NestedTest : public test::JobModeTest {};

        INSTANTIATE_TEST_SUITE_P(Modes, NestedTest, ::testing::ValuesIn(test::MODES), &test::get_mode_name);

        TEST_P(NestedTest, RunsJobsAddedByJobs) {
            ASSERT_TRUE(m_registry.add_parallel("physics"_sid, &run_tree, {.count = &count_owners}));
            GraphBuilder builder;
            builder.add("physics");
            const Result<JobGraph> graph = compile(m_registry, builder.get());
            ASSERT_TRUE(graph);
            JobGraphInstance instance(m_allocator);
            ASSERT_TRUE(instance.initialize(graph.value()));
            Owner owner;
            instance.bind("physics"_sid, &owner);
            for (u32 i = 1; i <= 100; ++i) {
                m_system.execute(instance);
                ASSERT_EQ(owner.trees.load(), i * 8);
            }
        }

        void do_nothing(JobContext&, void*) {}

        void fail_nested(JobContext& context, void*) {
            context.fail(StatusCode::Overflow);
        }

        void own_failing_group(JobContext& context, void*) {
            NestedJobGroup group(context);
            EXPECT_EQ(group.initialize(0), StatusCode::InvalidArgument);
            EXPECT_EQ(group.initialize(1'000'000), StatusCode::OutOfCapacity);
            EXPECT_TRUE(group.initialize(2));
            EXPECT_TRUE(group.add(&fail_nested, nullptr));
            group.wait();
        }

        TEST_P(NestedTest, ReportsFailuresToTheTaskOfTheOwner) {
            CompletionQueue queue;
            ASSERT_TRUE(queue.initialize({m_allocator, 1}));
            ASSERT_TRUE(m_system.submit({.function = &own_failing_group, .queue = &queue}));
            queue.drain([](const Completion& completion) { EXPECT_EQ(completion.status, StatusCode::Overflow); });
        }

        void fill_group(JobContext& context, void*) {
            NestedJobGroup group(context);
            EXPECT_TRUE(group.initialize(2));
            EXPECT_TRUE(group.add(&do_nothing, nullptr));
            EXPECT_TRUE(group.add(&do_nothing, nullptr));
            EXPECT_EQ(group.add(&do_nothing, nullptr), StatusCode::OutOfCapacity);
            group.wait();
            EXPECT_TRUE(group.add(&do_nothing, nullptr));
            group.wait();
        }

        void nest_twice(JobContext& context, void*) {
            const NestedJobGroup group(context);
        }

        void own_nested_owner(JobContext& context, void*) {
            NestedJobGroup group(context);
            static_cast<void>(group.initialize(1));
            static_cast<void>(group.add(&nest_twice, nullptr));
            group.wait();
        }

        void forget_to_wait(JobContext& context, void*) {
            NestedJobGroup group(context);
            static_cast<void>(group.initialize(1));
            static_cast<void>(group.add(&do_nothing, nullptr));
        }

        /** @brief Serial mode keeps finished slots from racing with the capacity checks. */
        void run_serial(JobFunction function) {
            SystemAllocator allocator;
            CompletionQueue queue;
            JobSystem       system;
            static_cast<void>(queue.initialize({allocator, 1}));
            static_cast<void>(system.initialize({.frame_worker_count = 0, .background_worker_count = 0}));
            static_cast<void>(system.submit({.function = function, .queue = &queue}));
            queue.drain([](const Completion&) {});
        }

        TEST(NestedCapacityTest, ReusesFinishedSlots) {
            run_serial(&fill_group);
        }

        TEST(NestedDeathTest, RejectsNestingAndMissingWait) {
            EXPECT_EXIT(run_serial(&own_nested_owner), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(run_serial(&forget_to_wait), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

    } // namespace
} // namespace wmoge::jobs
