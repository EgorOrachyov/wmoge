// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "service_test_utils.hpp"

#include <cstdlib>

namespace wmoge::di {
    namespace {

        using test::record;
        using test::ServiceTest;

        struct First {
            ~First() { record("-first"); }

            Status initialize() {
                record("init_first");
                return StatusCode::Ok;
            }
            void shutdown() { record("stop_first"); }
        };

        struct SecondDesc {
            StatusCode result = StatusCode::Ok;
        };

        struct Second {
            explicit Second(First&) {}
            ~Second() { record("-second"); }

            Status initialize(const SecondDesc& desc) {
                record("init_second");
                return desc.result;
            }
            void shutdown() { record("stop_second"); }
        };

        struct Third {
            explicit Third(Second&) {}

            Status initialize() {
                record("init_third");
                return StatusCode::Ok;
            }
            void shutdown() { record("stop_third"); }
        };

        struct CountedDesc {
            explicit CountedDesc(int& in_count)
                : count(&in_count) {
                ++*count;
            }
            CountedDesc(const CountedDesc& other)
                : count(other.count) {
                ++*count;
            }
            ~CountedDesc() { --*count; }
            CountedDesc& operator=(const CountedDesc&) = delete;

            int* count;
        };

        struct Counted {
            Status initialize(const CountedDesc&) { return StatusCode::Ok; }
            void shutdown() {}
        };

    } // namespace

    template<>
    struct ServiceTraits<First> {
        static constexpr StringView NAME = "test.first";
    };

    template<>
    struct ServiceTraits<Second> {
        static constexpr StringView NAME = "test.second";
    };

    template<>
    struct ServiceTraits<Third> {
        static constexpr StringView NAME = "test.third";
    };

    template<>
    struct ServiceTraits<Counted> {
        static constexpr StringView NAME = "test.counted";
    };

    namespace {

        void bind_services(ServiceRegistry& registry, StatusCode second) {
            registry.bind<Third>().to_self().with<Second>().lifecycle();
            registry.bind<Second>().to_self().with<First>().lifecycle(SecondDesc{second});
            registry.bind<First>().to_self().lifecycle();
            registry.require<Third>();
        }

        TEST_F(ServiceTest, InitializesInOrderAndStopsInReverse) {
            bind_services(m_registry, StatusCode::Ok);
            {
                ServiceContainer container(m_allocator);
                ASSERT_TRUE(container.construct(m_registry));
                ServiceLifecycle lifecycle(m_allocator);
                ASSERT_TRUE(lifecycle.initialize(m_registry, container));
                m_registry.release();
                EXPECT_EQ(s_events, "init_first init_second init_third ");
                s_events.clear();
            }
            EXPECT_EQ(s_events, "stop_third stop_second stop_first -second -first ");
        }

        TEST_F(ServiceTest, RollsBackAttemptedServices) {
            bind_services(m_registry, StatusCode::Overflow);
            {
                ServiceContainer container(m_allocator);
                ASSERT_TRUE(container.construct(m_registry));
                ServiceLifecycle lifecycle(m_allocator);
                EXPECT_EQ(lifecycle.initialize(m_registry, container).get_code(), StatusCode::Overflow);
                EXPECT_EQ(s_events, "init_first init_second stop_second stop_first ");
                lifecycle.shutdown();
                EXPECT_EQ(s_events, "init_first init_second stop_second stop_first ");
            }
            EXPECT_TRUE(has_log("test.second"));
        }

        TEST_F(ServiceTest, DetachesFromContainerAfterShutdown) {
            bind_services(m_registry, StatusCode::Ok);
            ServiceLifecycle lifecycle(m_allocator);
            {
                ServiceContainer container(m_allocator);
                ASSERT_TRUE(container.construct(m_registry));
                ASSERT_TRUE(lifecycle.initialize(m_registry, container));
                lifecycle.shutdown();
            }
            const auto events = s_events;
            lifecycle.shutdown();
            EXPECT_EQ(s_events, events);
        }

        TEST_F(ServiceTest, LeavesServicesConstructedOnRecordAllocationFailure) {
            bind_services(m_registry, StatusCode::Ok);
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            m_allocator.fail_at = m_allocator.calls + 1;
            ServiceLifecycle lifecycle(m_allocator);
            EXPECT_EQ(lifecycle.initialize(m_registry, container).get_code(), StatusCode::OutOfMemory);
            EXPECT_TRUE(s_events.empty());
        }

        TEST_F(ServiceTest, OwnsDescriptorCopies) {
            int count = 0;
            m_registry.bind<Counted>().to_self().lifecycle(CountedDesc(count));
            EXPECT_EQ(count, 1);
            m_registry.replace<Counted>().to_self().lifecycle(CountedDesc(count));
            EXPECT_EQ(count, 1);
            m_registry.release();
            EXPECT_EQ(count, 0);
        }

        using ServiceDeathTest = ServiceTest;

        TEST_F(ServiceDeathTest, RejectsDestructionOfRunningServices) {
            bind_services(m_registry, StatusCode::Ok);
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            ServiceLifecycle lifecycle(m_allocator);
            ASSERT_TRUE(lifecycle.initialize(m_registry, container));
            EXPECT_EXIT(container.destroy(), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

    } // namespace
} // namespace wmoge::di
