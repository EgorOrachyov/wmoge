// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/containers/completion_queue.hpp>
#include <wmoge/core/containers/fixed_pool.hpp>
#include <wmoge/core/emergency.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/uuid.hpp>

#include <gtest/gtest.h>

#include <format>
#include <thread>
#include <type_traits>

namespace wmoge {

    namespace {

        static_assert("hello"_sid.hash() == 0xa430d84680aabd0bull);
        static_assert(""_sid.is_null());
        static_assert(!std::is_convertible_v<PersistentId<int>, PersistentId<float>>);

        TEST(CoreIdentity, ExactTextAndStableChecksums) {
            FixedString<6> s("abc");
            EXPECT_TRUE(s == FixedString<3>("abc"));
            EXPECT_FALSE(s == FixedString<8>("abcd"));
            s.append(s);
            EXPECT_TRUE(s.full());
            EXPECT_FALSE(s.try_push_back('x'));
            EXPECT_EQ(s.view(), "abcabc");
            s.assign(s.view().substr(1, 3));
            EXPECT_EQ(s.view(), "bca");
            EXPECT_EQ(s.c_str()[3], 0);
            EXPECT_EQ(StringId::from_string("hello"), "hello"_sid);
            EXPECT_NE("a\0b"_sid, "a"_sid);
            EXPECT_EQ(compute_checksum({}), 0x2d06800538d394c2ull);
            const char abc[] = "abc";
            EXPECT_EQ(compute_checksum(std::as_bytes(Span<const char>{abc, 3})), 0x78af5f94892f3950ull);
            report_emergency({});
        }

        TEST(CoreFormat, HandlesTypesAndPreservesDestinationOnFailure) {
            char buf[4];
            EXPECT_EQ(format_to(buf, "{}", 123), "123");
            EXPECT_FALSE(try_format_to(buf, "{}", 1234));
            EXPECT_EQ(buf[0], 0);
            FixedString<3> dst("abc");
            EXPECT_FALSE(try_format_to(dst, "{}", 1234));
            EXPECT_EQ(dst.view(), "abc");
            FixedPool<int, 1> pool;
            const auto        h    = pool.emplace(1);
            auto              text = wmoge::format<
                96>("{} {} {} {} {:.2f} {} {}", dst, Status{}, StatusCode::Overflow, ""_sid, 12.25, h, true);
            EXPECT_EQ(text.view(), "abc Ok Overflow 0 12.25 4294967296 true");
        }

        TEST(CoreFormat, NeverSelectsUnboundedStandardOverload) {
            char       buf[8];
            StringView name = "name";
            static_assert(std::is_same_v<decltype(format_to(buf, "{}", name)), StringView>);
            EXPECT_EQ(format_to(buf, "{} {}", name, 12), "name 12");
        }

        class Sink final : public LogSink {
        public:
            void write(const LogMessage& msg) noexcept override {
                ++count;
                last.assign(msg.text);
                WG_LOG_ERROR(LOG_CORE, "recursive");
            }

            int              count = 0;
            FixedString<511> last;
        };

        TEST(CoreLog, FiltersDropsDrainsAndTerminatesUtf8) {
            SystemAllocator allocator;
            Sink            sink;
            LogCategory     category{"test"};
            ASSERT_TRUE(log::initialize({allocator, sink, 1}));
            const auto sequence = memory::get_allocation_sequence();
            int        calls    = 0;
            category.enabled    = false;
            WG_LOG_ERROR(category, "{}", ++calls);
            category.enabled = true;
            category.minimum = LogLevel::Warning;
            WG_LOG_INFO(category, "{}", ++calls);
            EXPECT_EQ(calls, 0);
            WG_LOG_ERROR(category, "number {}", ++calls);
            WG_LOG_ERROR(category, "dropped");
            EXPECT_EQ(sink.count, 0);
            EXPECT_EQ(log::dropped_messages(), 1u);
            log::flush();
            EXPECT_EQ(sink.count, 1);
            EXPECT_EQ(sink.last.view(), "number 1");
            WG_LOG_ERROR(category, "{:507}{}", "", "â‚¬â‚¬");
            log::shutdown();
            EXPECT_EQ(sink.count, 2);
            EXPECT_EQ(sink.last.size(), 510u);
            EXPECT_TRUE(sink.last.view().ends_with("..."));
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
        }

        TEST(CoreLog, AccountsForAllConcurrentProducers) {
            SystemAllocator allocator;
            Sink            sink;
            ASSERT_TRUE(log::initialize({allocator, sink, 64}));
            std::thread workers[4];
            for (auto& worker : workers) {
                worker = std::thread([] {
                    for (int i = 0; i < 256; ++i) {
                        WG_LOG_ERROR(LOG_CORE, "{}", i);
                    }
                });
            }
            for (auto& worker : workers) {
                worker.join();
            }
            log::shutdown();
            EXPECT_EQ(static_cast<u64>(sink.count) + log::dropped_messages(), 1024u);
        }

        TEST(CoreQueueDeathTest, RejectsOutstandingReservations) {
            SystemAllocator allocator;
            EXPECT_EXIT(
                {
                    CompletionQueue<int> queue;
                    WG_VERIFY(queue.initialize({allocator, 1}));
                    WG_VERIFY(queue.try_reserve());
                },
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
        }

        TEST(CoreCompletion, DrainWaitsForNotificationAfterSlotReuse) {
            struct State {
                std::atomic<bool> entered{false};
                std::atomic<bool> resume{false};
                std::atomic<int>  received{0};
            } state;

            SystemAllocator      allocator;
            CompletionQueue<int> queue;
            const auto           notify = [](void* context, int value) noexcept {
                if (value == 1) {
                    auto& shared = *static_cast<State*>(context);
                    shared.entered.store(true);
                    shared.entered.notify_one();
                    shared.resume.wait(false);
                    shared.received.store(value);
                }
            };
            ASSERT_TRUE(queue.initialize({allocator, 1, &state, notify}));
            ASSERT_TRUE(queue.try_reserve());
            std::thread producer([&] { queue.publish(1); });
            state.entered.wait(false);
            int first = 0;
            EXPECT_EQ(queue.poll({&first, 1}), 1u);
            EXPECT_EQ(first, 1);
            WG_VERIFY(queue.try_reserve());
            queue.publish(2);
            queue.drain([&](int value) {
                EXPECT_EQ(value, 2);
                state.resume.store(true);
                state.resume.notify_one();
            });
            EXPECT_EQ(state.received.load(), 1);
            producer.join();
        }

        TEST(CoreCompletion, DeliversAllReservationsAcrossWorkers) {
            SystemAllocator      allocator;
            CompletionQueue<int> queue;
            std::atomic<int>     signals{0};
            ASSERT_TRUE(queue.initialize({allocator, 256, &signals, [](void* p, int) noexcept {
                                              ++*static_cast<std::atomic<int>*>(p);
                                          }}));
            EXPECT_FALSE(queue.wait(std::chrono::milliseconds(0)));
            ASSERT_TRUE(queue.try_reserve(256));
            EXPECT_FALSE(queue.try_reserve(1));
            std::thread workers[4];
            for (int i = 0; i < 4; ++i) {
                workers[i] = std::thread([&, i] {
                    for (int j = 0; j < 64; ++j) {
                        queue.publish(i * 64 + j);
                    }
                });
            }

            EXPECT_TRUE(queue.wait(std::chrono::seconds(5)));
            bool seen[256]{};
            queue.drain([&](int i) {
                EXPECT_FALSE(seen[i]);
                seen[i] = true;
            });
            EXPECT_EQ(signals.load(), 256);
            for (auto& worker : workers) {
                worker.join();
            }

            for (bool received : seen) {
                EXPECT_TRUE(received);
            }

            EXPECT_TRUE(queue.try_reserve(2));
            queue.publish(42);
            queue.publish(43);
            int dest[2]{};
            EXPECT_EQ(queue.poll(dest), 2u);
            EXPECT_EQ(dest[1], 43);
            queue.drain([](int) { FAIL(); });
        }

    } // namespace

} // namespace wmoge
