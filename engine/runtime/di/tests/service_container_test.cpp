// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "service_test_utils.hpp"

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/di/core_services.hpp>

#include <cstdlib>
#include <type_traits>

namespace wmoge::di {
    namespace {

        using test::record;
        using test::ServiceTest;
        using test::TestAllocator;

        struct A {
            A() { record("+a"); }
            ~A() { record("-a"); }
        };

        struct B {
            explicit B(A& in_a)
                : a(in_a) {
                record("+b");
            }
            ~B() { record("-b"); }

            A& a;
        };

        struct C {
            C(B& in_b, A* in_a)
                : b(in_b),
                  a(in_a) {
                record("+c");
            }
            ~C() { record("-c"); }

            B& b;
            A* a;
        };

        struct Unused {
            Unused() { record("+unused"); }
        };

        struct Padding {
            virtual ~Padding() = default;
            u64 value          = 1;
        };

        class Device {
        public:
            virtual int get_id() const = 0;

        protected:
            ~Device() = default;
        };

        class OffsetDevice final : public Padding, public Device {
        public:
            OffsetDevice() = default;
            explicit OffsetDevice(int id)
                : m_id(id) {}
            ~OffsetDevice() override { record("-offset"); }

            int get_id() const override { return m_id; }

        private:
            int m_id = 7;
        };

        class NullDevice final : public Device {
        public:
            int get_id() const override { return 0; }
        };

        struct alignas(256) Aligned {
            byte data[256]{};
        };

        struct Immovable {
            Immovable(A& in_a, int in_value)
                : a(in_a),
                  value(in_value) {}
            Immovable(const Immovable&)            = delete;
            Immovable& operator=(const Immovable&) = delete;

            A&  a;
            int value;
        };

        struct LoopA;
        struct LoopB;
        struct LoopC;
        struct LoopD;

        struct LoopA {
            explicit LoopA(LoopB&) { record("+loop"); }
        };

        struct LoopB {
            explicit LoopB(LoopA*) { record("+loop"); }
        };

        struct LoopC {
            explicit LoopC(LoopC&) { record("+loop"); }
        };

        struct LoopD {
            LoopD(LoopA&, LoopC&) { record("+loop"); }
        };

        struct Unregistered {};

        struct BadName {};

    } // namespace

    template<>
    struct ServiceTraits<A> {
        static constexpr StringView NAME = "test.a";
    };

    template<>
    struct ServiceTraits<B> {
        static constexpr StringView NAME = "test.b";
    };

    template<>
    struct ServiceTraits<C> {
        static constexpr StringView NAME = "test.c";
    };

    template<>
    struct ServiceTraits<Unused> {
        static constexpr StringView NAME = "test.unused";
    };

    template<>
    struct ServiceTraits<Device> {
        static constexpr StringView NAME = "test.device";
    };

    template<>
    struct ServiceTraits<Aligned> {
        static constexpr StringView NAME = "test.aligned";
    };

    template<>
    struct ServiceTraits<Immovable> {
        static constexpr StringView NAME = "test.immovable";
    };

    template<>
    struct ServiceTraits<LoopA> {
        static constexpr StringView NAME = "test.loop_a";
    };

    template<>
    struct ServiceTraits<LoopB> {
        static constexpr StringView NAME = "test.loop_b";
    };

    template<>
    struct ServiceTraits<LoopC> {
        static constexpr StringView NAME = "test.loop_c";
    };

    template<>
    struct ServiceTraits<LoopD> {
        static constexpr StringView NAME = "test.loop_d";
    };

    template<>
    struct ServiceTraits<BadName> {
        static constexpr StringView NAME = "Bad";
    };

    namespace {

        static_assert(ServiceContract<A> && ServiceContract<Allocator> && ServiceContract<PageAllocator>);
        static_assert(!ServiceContract<Unregistered> && !ServiceContract<const A> && !ServiceContract<BadName>);
        static_assert(detail::is_service_name("render.gpu_2d") && !detail::is_service_name("render"));
        static_assert(!detail::is_service_name("render.") && !detail::is_service_name("a..b"));
        static_assert(detail::ServiceImplementation<OffsetDevice, Device>);
        static_assert(!detail::ServiceImplementation<A, Device> && !detail::ServiceImplementation<Device, Device>);
        static_assert(detail::ServiceValue<MemoryDomainId> && !detail::ServiceValue<A*>);
        static_assert(!detail::ServiceValue<std::string>);
        static_assert(!std::is_move_constructible_v<ServiceRegistry> && !std::is_copy_constructible_v<ServiceRegistry>);
        static_assert(!std::is_move_constructible_v<ServiceContainer>);
        static_assert(!std::is_move_constructible_v<ServiceLifecycle>);

        void bind_chain(ServiceRegistry& registry) {
            registry.bind<C>().to_self().with<B, Maybe<A>>();
            registry.bind<Unused>().to_self();
            registry.bind<B>().to_self().with<A>();
            registry.bind<A>().to_self();
        }

        TEST_F(ServiceTest, OrdersDependenciesAndDestroysInReverse) {
            bind_chain(m_registry);
            m_registry.require<C>();
            m_registry.require<A>();
            m_registry.require<A>();
            {
                ServiceContainer container(m_allocator);
                ASSERT_TRUE(container.construct(m_registry));
                EXPECT_EQ(s_events, "+a +b +c ");
                EXPECT_EQ(&container.get<C>().b.a, &container.get<A>());
                EXPECT_EQ(container.get<C>().a, &container.get<A>());
            }
            EXPECT_EQ(s_events, "+a +b +c -c -b -a ");
            EXPECT_TRUE(read_log().empty());
        }

        TEST_F(ServiceTest, BreaksTiesByRegistration) {
            m_registry.require<A>();
            m_registry.require<Unused>();
            m_registry.bind<Unused>().to_self();
            m_registry.bind<A>().to_self();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_EQ(s_events, "+unused +a ");
        }

        TEST_F(ServiceTest, SkipsUnreachableBindings) {
            bind_chain(m_registry);
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_TRUE(s_events.empty());
        }

        TEST_F(ServiceTest, PassesNullForAbsentOptional) {
            m_registry.bind<C>().to_factory([](A* a) -> C {
                static A s_a;
                static B s_b(s_a);
                record(a ? "bound" : "null");
                return C(s_b, a);
            });
            m_registry.require<C>();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_EQ(container.get<C>().a, nullptr);
            EXPECT_NE(s_events.find("null +c "), std::string::npos);
        }

        TEST_F(ServiceTest, BuildsImmovableServiceInPlace) {
            m_registry.bind<A>().to_self();
            m_registry.bind<Immovable>().to_factory([](A& a) { return Immovable(a, 5); });
            m_registry.require<Immovable>();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_EQ(container.get<Immovable>().value, 5);
        }

        TEST_F(ServiceTest, PassesIdentityValues) {
            m_registry.bind<A>().to_self();
            m_registry.bind<Immovable>().to_self().with<A>(42);
            m_registry.require<Immovable>();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_EQ(container.get<Immovable>().value, 42);
        }

        TEST_F(ServiceTest, ConvertsInterfaceAtNonzeroOffset) {
            m_registry.bind<Device>().to<OffsetDevice>().with<>(9);
            m_registry.require<Device>();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            auto& device = container.get<Device>();
            EXPECT_NE(static_cast<void*>(&device), static_cast<void*>(static_cast<OffsetDevice*>(&device)));
            EXPECT_EQ(device.get_id(), 9);
            container.destroy();
            EXPECT_EQ(s_events, "-offset ");
            container.destroy();
            EXPECT_EQ(s_events, "-offset ");
        }

        TEST_F(ServiceTest, LeavesBorrowedInstancesAlive) {
            {
                OffsetDevice device(3);
                {
                    m_registry.bind<Device>().to_instance(device);
                    m_registry.require<Device>();
                    ServiceContainer container(m_allocator);
                    ASSERT_TRUE(container.construct(m_registry));
                    EXPECT_EQ(&container.get<Device>(), &device);
                }
                EXPECT_TRUE(s_events.empty());
            }
            EXPECT_EQ(s_events, "-offset ");
        }

        TEST_F(ServiceTest, RespectsExtendedAlignment) {
            m_registry.bind<A>().to_self();
            m_registry.bind<Aligned>().to_self();
            m_registry.require<A>();
            m_registry.require<Aligned>();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_EQ(reinterpret_cast<uptr>(&container.get<Aligned>()) % 256, 0u);
        }

        TEST_F(ServiceTest, ReplacesOnceAndKeepsPosition) {
            m_registry.bind<Device>().to<OffsetDevice>();
            m_registry.bind<Unused>().to_self();
            m_registry.replace<Device>().to_factory([] {
                record("null");
                return NullDevice();
            });
            m_registry.require<Unused>();
            m_registry.require<Device>();
            {
                ServiceContainer container(m_allocator);
                ASSERT_TRUE(container.construct(m_registry));
                EXPECT_EQ(container.get<Device>().get_id(), 0);
                EXPECT_EQ(s_events, "null +unused ");
            }

            ServiceRegistry registry(m_allocator);
            ASSERT_TRUE(registry.initialize({}));
            registry.replace<Device>().to<NullDevice>();
            registry.bind<Device>().to<OffsetDevice>();
            registry.replace<Device>().to<NullDevice>();
            registry.replace<Device>().to<NullDevice>();
            ServiceContainer container(m_allocator);
            EXPECT_EQ(container.construct(registry).get_code(), StatusCode::InvalidArgument);
            EXPECT_TRUE(has_log("replacement without an existing binding"));
            EXPECT_TRUE(has_log("binding replaced twice"));
        }

        TEST_F(ServiceTest, ReportsIndependentFailuresBeforeConstruction) {
            m_registry.bind<Unused>().to_self();
            m_registry.bind<Unused>().to_self();
            m_registry.bind<C>().to_self().with<B, Maybe<A>>();
            m_registry.bind<B>().to_self().with<A>();
            m_registry.require<Unused>();
            m_registry.require<C>();
            m_registry.require<Device>();
            ServiceContainer container(m_allocator);
            EXPECT_EQ(container.construct(m_registry).get_code(), StatusCode::InvalidArgument);
            EXPECT_TRUE(s_events.empty());
            EXPECT_TRUE(has_log("duplicate binding\n  test.unused"));
            EXPECT_TRUE(has_log("missing binding\n  test.c -> test.b -> test.a"));
            EXPECT_TRUE(has_log("missing root\n  test.device"));
#if WG_ENABLE_NON_RETAIL
            EXPECT_TRUE(has_log("registered at service_container_test.cpp:"));
#else
            EXPECT_FALSE(has_log(".cpp"));
#endif
        }

        TEST_F(ServiceTest, ReportsEveryCycle) {
            m_registry.bind<LoopD>().to_self().with<LoopA, LoopC>();
            m_registry.bind<LoopA>().to_self().with<LoopB>();
            m_registry.bind<LoopB>().to_self().with<Maybe<LoopA>>();
            m_registry.bind<LoopC>().to_self().with<LoopC>();
            m_registry.require<LoopD>();
            ServiceContainer container(m_allocator);
            EXPECT_EQ(container.construct(m_registry).get_code(), StatusCode::InvalidArgument);
            EXPECT_TRUE(s_events.empty());
            EXPECT_TRUE(
                has_log("test.loop_a -> test.loop_b -> test.loop_a")
                || has_log("test.loop_b -> test.loop_a -> test.loop_b")
            );
            EXPECT_TRUE(has_log("test.loop_c -> test.loop_c"));
        }

        TEST_F(ServiceTest, ReportsIncompleteBinding) {
            static_cast<void>(m_registry.bind<A>());
            static_cast<void>(m_registry.bind<B>().to_self());
            ServiceContainer container(m_allocator);
            EXPECT_EQ(container.construct(m_registry).get_code(), StatusCode::InvalidArgument);
            EXPECT_TRUE(has_log("binding without a provider\n  test.a"));
            EXPECT_TRUE(has_log("binding without a provider\n  test.b"));
        }

        TEST_F(ServiceTest, ReportsExhaustedCapacity) {
            const ServiceRegistryDesc cases[] = {
                {.max_bindings = 2},
                {.max_dependencies = 2},
                {.value_bytes = 1},
            };
            for (const auto& desc : cases) {
                ServiceRegistry registry(m_allocator);
                ASSERT_TRUE(registry.initialize(desc));
                registry.bind<A>().to_self();
                registry.bind<B>().to_self().with<A>();
                registry.bind<C>().to_self().with<B, Maybe<A>>();
                registry.bind<Immovable>().to_self().with<A>(1);
                registry.require<C>();
                ServiceContainer container(m_allocator);
                EXPECT_EQ(container.construct(registry).get_code(), StatusCode::OutOfCapacity);
            }
            EXPECT_TRUE(s_events.empty());
            EXPECT_TRUE(has_log("binding capacity exceeded"));
            EXPECT_TRUE(has_log("dependency capacity exceeded"));
            EXPECT_TRUE(has_log("startup value capacity exceeded"));

            ServiceRegistry registry(m_allocator);
            EXPECT_EQ(registry.initialize({.max_bindings = 0}).get_code(), StatusCode::InvalidArgument);
        }

        TEST_F(ServiceTest, ReturnsStorageAfterEveryAllocationFailure) {
            bind_chain(m_registry);
            m_registry.require<C>();
            const usize registry_live = m_allocator.live;
            bool        succeeded     = false;
            for (usize i = 1; !succeeded && i < 64; ++i) {
                s_events.clear();
                m_allocator.calls   = 0;
                m_allocator.fail_at = i;
                {
                    ServiceContainer container(m_allocator);
                    const Status     status = container.construct(m_registry);
                    succeeded               = status.is_ok();
                    if (!succeeded) {
                        EXPECT_EQ(status.get_code(), StatusCode::OutOfMemory);
                        EXPECT_TRUE(s_events.empty());
                    }
                }
                EXPECT_EQ(m_allocator.live, registry_live);
            }
            EXPECT_TRUE(succeeded);

            m_allocator.fail_at = 0;
            for (usize i = 1; i <= 5; ++i) {
                TestAllocator   allocator;
                ServiceRegistry registry(allocator);
                allocator.fail_at = i;
                EXPECT_EQ(registry.initialize({}).get_code(), StatusCode::OutOfMemory);
                EXPECT_EQ(allocator.live, 0u);
            }
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(ServiceTest, KeepsInspectionGraph) {
            A a;
            m_registry.bind<C>().to_self().with<B, Maybe<A>>();
            m_registry.bind<B>().to_self().with<A>();
            m_registry.bind<A>().to_instance(a);
            m_registry.require<C>();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            m_registry.release();
            const auto graph = container.get_graph();
            ASSERT_EQ(graph.size(), 3u);
            EXPECT_EQ(graph[0].name, "test.a");
            EXPECT_TRUE(graph[0].external);
            EXPECT_EQ(graph[2].name, "test.c");
            EXPECT_NE(graph[2].origin.line(), 0u);
            ASSERT_EQ(graph[2].dependencies.size(), 2u);
            EXPECT_EQ(graph[2].dependencies[0], 1u);
            EXPECT_EQ(graph[2].dependencies[1], 0u);
        }
#endif

        using ServiceDeathTest = ServiceTest;

        TEST_F(ServiceDeathTest, RejectsAccessToOtherServices) {
            bind_chain(m_registry);
            m_registry.require<C>();
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_EXIT(static_cast<void>(container.get<A>()), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST_F(ServiceDeathTest, RejectsRegistrationAfterConstruction) {
            ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_registry));
            EXPECT_EXIT(m_registry.bind<A>().to_self(), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

    } // namespace
} // namespace wmoge::di
