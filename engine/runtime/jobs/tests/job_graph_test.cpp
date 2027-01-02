// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "jobs_test_utils.hpp"

#include <wmoge/core/format.hpp>

#include <initializer_list>
#include <memory>

namespace wmoge::jobs {
    namespace {

        using test::GraphBuilder;

        void do_nothing(JobContext&, void*) {}

        u32 count_nothing(void*) {
            return 0;
        }

        class JobGraphTest : public test::JobsTest {
        protected:
            void SetUp() override {
                JobsTest::SetUp();
                ASSERT_TRUE(m_registry.initialize());
            }

            void add_jobs(std::initializer_list<StringView> names) {
                for (const StringView name : names) {
                    ASSERT_TRUE(m_registry.add_single(StringId::from_string(name), &do_nothing));
                }
            }

            void TearDown() override {
                std::destroy_at(&m_registry);
                std::construct_at(&m_registry, m_allocator);
                JobsTest::TearDown();
            }

            JobRegistry m_registry{m_allocator};
        };

        TEST_F(JobGraphTest, RejectsInvalidRegistrations) {
            ASSERT_TRUE(m_registry.add_single("a"_sid, &do_nothing));
            EXPECT_EQ(m_registry.add_main_thread("a"_sid, &do_nothing), StatusCode::InvalidArgument);
            EXPECT_EQ(m_registry.add_single({}, &do_nothing), StatusCode::InvalidArgument);
            EXPECT_EQ(m_registry.add_single("b"_sid, nullptr), StatusCode::InvalidArgument);
            EXPECT_EQ(m_registry.add_parallel("b"_sid, &do_nothing, {}), StatusCode::InvalidArgument);
            EXPECT_EQ(
                m_registry.add_parallel("b"_sid, &do_nothing, {.count = &count_nothing, .grain = 0}),
                StatusCode::InvalidArgument
            );
            EXPECT_EQ(m_registry.size(), 1u);
        }

        TEST_F(JobGraphTest, RejectsRegistrationsBeyondCapacity) {
            JobRegistry registry(m_allocator);
            ASSERT_TRUE(registry.initialize({.max_jobs = 2, .max_accesses = 1}));
            EXPECT_EQ(
                registry.add_single("a"_sid, &do_nothing, {.reads = {"x"_sid}, .writes = {"y"_sid}}),
                StatusCode::OutOfCapacity
            );
            ASSERT_TRUE(registry.add_single("a"_sid, &do_nothing, {.reads = {"x"_sid}}));
            ASSERT_TRUE(registry.add_single("b"_sid, &do_nothing));
            EXPECT_EQ(registry.add_single("c"_sid, &do_nothing), StatusCode::OutOfCapacity);
        }

        TEST_F(JobGraphTest, FreezesTheRegistryWithTheFirstGraph) {
            add_jobs({"a", "unused"});
            GraphBuilder builder("frame");
            builder.add("a");
            const Result<JobGraph> graph = compile(m_registry, builder.get());
            ASSERT_TRUE(graph);
            EXPECT_EQ(graph.value().size(), 1u);
            EXPECT_TRUE(m_registry.is_frozen());
            EXPECT_EQ(m_registry.add_single("b"_sid, &do_nothing), StatusCode::InvalidArgument);
            EXPECT_TRUE(compile(m_registry, builder.get()));
#if WG_ENABLE_VALIDATION
            EXPECT_TRUE(has_log("Graph 'frame' does not use registered job"));
#endif
        }

        TEST_F(JobGraphTest, ReportsAllErrorsTogether) {
            add_jobs({"a", "b"});
            GraphBuilder builder("frame");
            builder.add("a", {"missing"}).grain = 4;
            builder.add("unknown").priority     = static_cast<Priority>(7);
            builder.add("b").grain              = 0;
            builder.add("a");
            EXPECT_EQ(compile(m_registry, builder.get()).status(), StatusCode::InvalidArgument);
            EXPECT_TRUE(has_log("Graph 'frame': unknown job 'unknown'"));
            EXPECT_TRUE(has_log("Graph 'frame': job 'a' appears twice"));
            EXPECT_TRUE(has_log("Graph 'frame': job 'a' depends on 'missing', which is not in the graph"));
            EXPECT_TRUE(has_log("Graph 'frame': job 'a' has an invalid grain"));
            EXPECT_TRUE(has_log("Graph 'frame': job 'b' has an invalid grain"));
            EXPECT_TRUE(has_log("Graph 'frame': job 'unknown' has an invalid priority"));
        }

        TEST_F(JobGraphTest, ReportsEveryCycle) {
            add_jobs({"a", "b", "c", "self", "after_cycle"});
            GraphBuilder builder;
            builder.add("after_cycle", {"a"});
            builder.add("a", {"c"});
            builder.add("b", {"a"});
            builder.add("c", {"b"});
            builder.add("self", {"self"});
            EXPECT_EQ(compile(m_registry, builder.get()).status(), StatusCode::InvalidArgument);
            EXPECT_TRUE(has_log("dependency cycle: a after c after b after a"));
            EXPECT_TRUE(has_log("dependency cycle: self after self"));
            EXPECT_FALSE(has_log("after_cycle"));
        }

#if WG_ENABLE_VALIDATION
        TEST_F(JobGraphTest, RejectsUnorderedAccess) {
            ASSERT_TRUE(m_registry.add_single("read"_sid, &do_nothing, {.reads = {"poses"_sid}}));
            ASSERT_TRUE(m_registry.add_single("read_too"_sid, &do_nothing, {.reads = {"poses"_sid}}));
            ASSERT_TRUE(m_registry.add_single("middle"_sid, &do_nothing));
            ASSERT_TRUE(m_registry.add_single("write"_sid, &do_nothing, {.writes = {"poses"_sid}}));

            GraphBuilder ordered;
            ordered.add("read", {"middle"});
            ordered.add("read_too", {"middle"});
            ordered.add("middle", {"write"});
            ordered.add("write");
            EXPECT_TRUE(compile(m_registry, ordered.get()));

            GraphBuilder unordered("frame");
            unordered.add("read", {"write"});
            unordered.add("read_too");
            unordered.add("write");
            EXPECT_EQ(compile(m_registry, unordered.get()).status(), StatusCode::InvalidArgument);
            const auto expected = format<256>(
                "Graph 'frame': jobs 'read_too' and 'write' access resource {} without a dependency",
                "poses"_sid
            );
            EXPECT_TRUE(has_log(expected));
            EXPECT_FALSE(has_log("jobs 'read' and"));
        }
#endif

        TEST_F(JobGraphTest, BindsOnlyJobsOfTheGraph) {
            add_jobs({"a", "b"});
            GraphBuilder builder;
            builder.add("a");
            const Result<JobGraph> graph = compile(m_registry, builder.get());
            ASSERT_TRUE(graph);
            JobGraphInstance instance(m_allocator);
            ASSERT_TRUE(instance.initialize(graph.value()));
            EXPECT_TRUE(instance.bind("a"_sid, this));
            EXPECT_FALSE(instance.bind("b"_sid, this));
        }

    } // namespace
} // namespace wmoge::jobs
