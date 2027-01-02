// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "io_test_utils.hpp"

#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/io_services.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <semaphore>
#include <thread>

namespace wmoge::io::test {
    namespace {

        using namespace std::chrono_literals;

        class AsyncIoTest : public IoTest {
        protected:
            void SetUp() override {
                IoTest::SetUp();
                ASSERT_TRUE(m_queue->initialize({.allocator = m_allocator, .capacity = 512}));
                ASSERT_TRUE(m_files.write_file("user:/data", m_data, Durability::Rebuildable));
                m_file = m_files.open("user:/data").value();
            }

            void TearDown() override {
                drain(*m_queue, m_files);
                if (m_file) {
                    m_files.close(m_file);
                }
                m_async->shutdown();
                m_queue.reset();
                IoTest::TearDown();
            }

            void start(const AsyncIoDesc& desc = {}) { ASSERT_TRUE(m_async->initialize(desc)); }

            /** @brief Collect completions in delivery order. */
            std::vector<Completion> collect(usize count) {
                std::vector<Completion> results(count);
                for (usize done = 0; done < count;) {
                    if (!m_queue->wait(20s)) {
                        ADD_FAILURE() << "Only " << done << " of " << count << " completions arrived";
                        return results;
                    }
                    done += m_queue->poll(Span<Completion>(results).subspan(done));
                }
                return results;
            }

            [[nodiscard]] static std::vector<u64> get_user_data(const std::vector<Completion>& results) {
                std::vector<u64> values;
                for (const Completion& result : results) {
                    values.push_back(result.user_data);
                }
                return values;
            }

            [[nodiscard]] ReadDesc
            make_read(Span<byte> destination, u64 user_data = 0, Priority priority = Priority::Normal) {
                return {
                    .file        = m_file,
                    .destination = destination,
                    .priority    = priority,
                    .queue       = m_queue.get(),
                    .user_data   = user_data,
                };
            }

            const Bytes                      m_data  = make_bytes((3 << 20) + 123);
            std::unique_ptr<AsyncIo>         m_async = std::make_unique<AsyncIo>(m_files);
            std::unique_ptr<CompletionQueue> m_queue = std::make_unique<CompletionQueue>();
            FileHandle                       m_file;
        };

        /** @brief Occupies IO threads inside a notification, so tests control when queued work starts. */
        class ThreadGate {
        public:
            ThreadGate(AsyncIo& async, Allocator& allocator, FileHandle file, u32 count)
                : m_count(count) {
                const auto notify = [](void* context, Completion) noexcept {
                    auto& gate = *static_cast<ThreadGate*>(context);
                    gate.m_entered.release();
                    gate.m_open.acquire();
                };
                EXPECT_TRUE(
                    m_queue.initialize({.allocator = allocator, .capacity = count, .context = this, .notify = notify})
                );
                for (u32 i = 0; i < count; ++i) {
                    EXPECT_TRUE(async.submit(ReadDesc{.file = file, .priority = Priority::High, .queue = &m_queue}));
                }
                for (u32 i = 0; i < count; ++i) {
                    m_entered.acquire();
                }
            }

            ~ThreadGate() {
                open(m_count);
                m_queue.drain([](const Completion&) {});
            }

            void open(u32 count) {
                m_count -= count;
                m_open.release(count);
            }

        private:
            std::counting_semaphore<> m_entered{0};
            std::counting_semaphore<> m_open{0};
            CompletionQueue           m_queue;
            u32                       m_count;
        };

        TEST_F(AsyncIoTest, ReadsChunkedAndEmptyRanges) {
            start();
            Bytes           whole(m_data.size());
            Bytes           part(1000);
            IoRequestHandle handle;
            ASSERT_TRUE(m_async->submit(make_read(whole, 1), &handle));
            ReadDesc middle = make_read(part, 2);
            middle.offset   = 777;
            ASSERT_TRUE(m_async->submit(middle));
            ASSERT_TRUE(m_async->submit(make_read({}, 3)));
            for (const Completion& result : collect(3)) {
                EXPECT_TRUE(result.status);
                EXPECT_FALSE(result.file);
                if (result.user_data == 1) {
                    EXPECT_EQ(result.request, handle);
                    EXPECT_EQ(result.byte_count, m_data.size());
                }
            }
            EXPECT_TRUE(whole == m_data);
            EXPECT_TRUE(std::equal(part.begin(), part.end(), m_data.begin() + 777));

            // Stale handles are ignored.
            m_async->cancel(handle);
            m_async->set_priority(handle, Priority::High);
        }

        TEST_F(AsyncIoTest, ReportsReadPastTheEndOnce) {
            start();
            Bytes data(m_data.size() + (3 << 20));
            ASSERT_TRUE(m_async->submit(make_read(data)));
            const Completion result = collect(1).front();
            EXPECT_EQ(result.status, StatusCode::EndOfData);
            EXPECT_EQ(result.byte_count, 0u);
            log::flush();
            EXPECT_EQ(std::ranges::count(m_sink.text, '\n'), 1);
        }

        TEST_F(AsyncIoTest, OpensFiles) {
            start();
            const OpenDesc opens[] = {
                {.path = "user:/data", .queue = m_queue.get(), .user_data = 0},
                {.path = "user:/none", .queue = m_queue.get(), .user_data = 1},
            };
            std::array<IoRequestHandle, 2> handles;
            ASSERT_TRUE(m_async->submit(opens, handles));
            for (const Completion& result : collect(2)) {
                EXPECT_EQ(result.request, handles[result.user_data]);
                if (result.user_data == 0) {
                    ASSERT_TRUE(result.file);
                    EXPECT_EQ(result.byte_count, m_data.size());
                    m_files.close(result.file);
                } else {
                    EXPECT_EQ(result.status, StatusCode::NotFound);
                    EXPECT_FALSE(result.file);
                }
            }
        }

        TEST_F(AsyncIoTest, RejectsBatchesAsAWhole) {
            start({.max_requests = 8});
            CompletionQueue small;
            ASSERT_TRUE(small.initialize({.allocator = m_allocator, .capacity = 2}));
            byte                  value{};
            std::vector<ReadDesc> reads(9, make_read(Span<byte>(&value, 1)));
            EXPECT_EQ(m_async->submit(reads), StatusCode::OutOfCapacity);

            reads.resize(3);
            reads[2].file = {};
            EXPECT_EQ(m_async->submit(reads), StatusCode::InvalidArgument);
            reads[2]       = reads[0];
            reads[2].queue = &small;
            EXPECT_EQ(m_async->submit(reads), StatusCode::InvalidArgument);
            for (ReadDesc& read : reads) {
                read.queue = &small;
            }
            EXPECT_EQ(m_async->submit(reads), StatusCode::OutOfCapacity);
            EXPECT_EQ(m_async->submit(ReadDesc{.file = m_file}), StatusCode::InvalidArgument);

            const WriteFileDesc writes[] = {
                {.path = "user:/x", .queue = m_queue.get()},
                {.path = "user:/../y", .queue = m_queue.get()},
            };
            EXPECT_EQ(m_async->submit(writes), StatusCode::InvalidArgument);
            EXPECT_EQ(m_files.get_info("user:/x").status(), StatusCode::NotFound);
            EXPECT_FALSE(m_queue->wait(0ms));

            // Rejected requests kept neither the file nor the root in use.
            m_files.close(m_file);
            m_file = {};
            m_files.remove_root("user");
        }

        TEST_F(AsyncIoTest, ReleasesSlotsBeforePublishing) {
            start({.max_requests = 1});
            byte value{};
            for (u32 i = 0; i < 2000; ++i) {
                ReadDesc read = make_read(Span<byte>(&value, 1), i);
                read.offset   = i;
                ASSERT_TRUE(m_async->submit(read));
                ASSERT_EQ(collect(1).front().user_data, i);
                ASSERT_EQ(value, m_data[i]);
            }
        }

        TEST_F(AsyncIoTest, CancelsQueuedRequests) {
            start({.thread_count = 2});
            Bytes data(1 << 20);
            {
                ThreadGate      gate(*m_async, m_allocator, m_file, 2);
                IoRequestHandle first;
                ASSERT_TRUE(m_async->submit(make_read(data, 1), &first));
                ASSERT_TRUE(m_async->submit(make_read(data, 2)));
                m_async->cancel(first);
                m_async->cancel(first);
                gate.open(1);
                const std::vector<Completion> results = collect(2);
                EXPECT_EQ(get_user_data(results), (std::vector<u64>{1, 2}));
                EXPECT_EQ(results.front().status, StatusCode::Cancelled);
                EXPECT_EQ(results.front().byte_count, 0u);
                EXPECT_TRUE(results.back().status);
            }
            {
                ThreadGate gate(*m_async, m_allocator, m_file, 2);
                for (u32 i = 0; i < 10; ++i) {
                    ASSERT_TRUE(m_async->submit(make_read(data)));
                    ASSERT_TRUE(
                        m_async->submit(WriteFileDesc{.path = "user:/w", .data = data, .queue = m_queue.get()})
                    );
                    ASSERT_TRUE(m_async->submit(OpenDesc{.path = "user:/data", .queue = m_queue.get()}));
                }
                m_async->cancel_all(*m_queue);
            }
            for (const Completion& result : collect(30)) {
                EXPECT_EQ(result.status, StatusCode::Cancelled);
            }
            EXPECT_EQ(m_files.get_info("user:/w").status(), StatusCode::NotFound);
            log::flush();
            EXPECT_EQ(m_sink.text, "");
        }

        TEST_F(AsyncIoTest, CancellationAlwaysCompletesOnce) {
            start();
            Bytes data(m_data.size());
            for (u32 i = 0; i < 200; ++i) {
                IoRequestHandle handle;
                ASSERT_TRUE(m_async->submit(make_read(data, i), &handle));
                if (i % 2 == 0) {
                    std::this_thread::yield();
                }
                m_async->cancel(handle);
                const Completion result = collect(1).front();
                ASSERT_EQ(result.user_data, i);
                ASSERT_TRUE(result.status.is_ok() || result.status == StatusCode::Cancelled);
            }
            EXPECT_FALSE(m_queue->wait(0ms));
        }

        TEST_F(AsyncIoTest, UrgentReadsOvertakeLargeOnes) {
            start({.thread_count = 2});
            Bytes      large(m_data.size());
            byte       value{};
            ThreadGate gate(*m_async, m_allocator, m_file, 2);
            ASSERT_TRUE(m_async->submit(make_read(large, 1, Priority::Low)));
            ASSERT_TRUE(m_async->submit(make_read(Span<byte>(&value, 1), 2, Priority::High)));
            IoRequestHandle raised;
            ASSERT_TRUE(m_async->submit(make_read(Span<byte>(&value, 1), 3, Priority::Low), &raised));
            m_async->set_priority(raised, Priority::Normal);
            gate.open(1);
            EXPECT_EQ(get_user_data(collect(3)), (std::vector<u64>{2, 3, 1}));
            EXPECT_TRUE(large == m_data);
        }

        TEST_F(AsyncIoTest, PreventsStarvation) {
            start({.thread_count = 2});
            byte       value{};
            ThreadGate gate(*m_async, m_allocator, m_file, 2);
            ASSERT_TRUE(m_async->submit(make_read(Span<byte>(&value, 1), 100, Priority::Low)));
            ASSERT_TRUE(m_async->submit(make_read(Span<byte>(&value, 1), 101, Priority::Normal)));
            for (u32 i = 0; i < 40; ++i) {
                ASSERT_TRUE(m_async->submit(make_read(Span<byte>(&value, 1), i, Priority::High)));
            }
            gate.open(1);
            const std::vector<u64> order = get_user_data(collect(42));
            EXPECT_EQ(std::min(order.at(16), order.at(17)), 100u);
            EXPECT_EQ(std::max(order.at(16), order.at(17)), 101u);
        }

        TEST_F(AsyncIoTest, OrdersWritesToOnePath) {
            start();
            constexpr u32            COUNT = 60;
            std::vector<std::string> texts;
            for (u32 i = 0; i < COUNT; ++i) {
                texts.push_back("version " + std::to_string(i));
            }
            const auto is_cancelled = [](u64 i) { return i % 10 == 0 || i == COUNT - 1; };
            {
                ThreadGate gate(*m_async, m_allocator, m_file, 4);
                for (u32 i = 0; i < COUNT; ++i) {
                    const WriteFileDesc desc{
                        .path       = "user:/new/save",
                        .data       = as_data(texts[i]),
                        .durability = Durability::Rebuildable,
                        .priority   = static_cast<Priority>((i * 7) % 3),
                        .queue      = m_queue.get(),
                        .user_data  = i,
                    };
                    IoRequestHandle handle;
                    ASSERT_TRUE(m_async->submit(desc, &handle));
                    if (is_cancelled(i)) {
                        m_async->cancel(handle);
                    }
                }
            }
            for (const Completion& result : collect(COUNT)) {
                const bool is_skipped = is_cancelled(result.user_data);
                EXPECT_EQ(result.status, is_skipped ? StatusCode::Cancelled : StatusCode::Ok);
                EXPECT_EQ(result.byte_count, is_skipped ? 0 : texts[result.user_data].size());
            }
            EXPECT_EQ(read_text("user:/new/save"), "version 58");
            EXPECT_EQ(count_entries("user:/new"), 1u);
            EXPECT_TRUE(m_files.remove_file("user:/new/save"));
            EXPECT_TRUE(m_files.remove_directory("user:/new"));
        }

        TEST_F(AsyncIoTest, WritesLeaveOneThreadForReads) {
            start({.thread_count = 2});
            constexpr u32 COUNT = 12;
            const auto    path  = [](u32 i) { return "user:/save_" + std::to_string(i); };
            {
                ThreadGate gate(*m_async, m_allocator, m_file, 2);
                for (u32 i = 0; i < COUNT; ++i) {
                    ASSERT_TRUE(m_async->submit(
                        WriteFileDesc{.path = path(i), .data = m_data, .queue = m_queue.get(), .user_data = i}
                    ));
                }
                byte value{};
                ASSERT_TRUE(m_async->submit(make_read(Span<byte>(&value, 1), 100)));
                gate.open(2);
                const std::vector<u64> order = get_user_data(collect(COUNT + 1));
                EXPECT_LT(std::ranges::find(order, 100u) - order.begin(), COUNT - 1);
            }
            for (u32 i = 0; i < COUNT; ++i) {
                EXPECT_TRUE(m_files.remove_file(path(i)));
            }
        }

        TEST_F(AsyncIoTest, LimitsByteRate) {
            start({.byte_rate = 10 << 20});
            Bytes      data(3 << 20);
            const auto begin = std::chrono::steady_clock::now();
            ASSERT_TRUE(m_async->submit(make_read(data)));
            EXPECT_TRUE(collect(1).front().status);
            // The initial budget covers the first chunk, and the third one waits until the second is paid for.
            EXPECT_GE(std::chrono::steady_clock::now() - begin, 90ms);
        }

        TEST_F(AsyncIoTest, DrainClosesUnclaimedFiles) {
            start();
            for (u32 i = 0; i < 10; ++i) {
                ASSERT_TRUE(m_async->submit(OpenDesc{.path = "user:/data", .queue = m_queue.get()}));
            }
            drain(*m_queue, m_files);
            m_files.close(m_file);
            m_file = {};
            m_files.remove_root("user");
        }

        TEST_F(AsyncIoTest, SubmitsFromManyThreadsWithoutAllocation) {
            start({.max_requests = 64});
            constexpr u32            PER_THREAD = 2000;
            constexpr u32            THREADS    = 4;
            const u64                sequence   = memory::get_allocation_sequence();
            std::vector<std::thread> threads;
            for (u32 t = 0; t < THREADS; ++t) {
                threads.emplace_back([&] {
                    byte value{};
                    for (u32 i = 0; i < PER_THREAD; ++i) {
                        // Empty reads never touch the destination, which outlives neither the loop nor the request.
                        const ReadDesc  read = make_read(Span<byte>(&value, 0), i, static_cast<Priority>(i % 3));
                        IoRequestHandle handle;
                        while (m_async->submit(read, &handle) == StatusCode::OutOfCapacity) {
                            std::this_thread::yield();
                        }
                        if (i % 5 == 0) {
                            m_async->cancel(handle);
                        } else if (i % 7 == 0) {
                            m_async->set_priority(handle, Priority::High);
                        }
                    }
                });
            }
            EXPECT_EQ(collect(THREADS * PER_THREAD).size(), THREADS * PER_THREAD);
            for (std::thread& thread : threads) {
                thread.join();
            }
            EXPECT_FALSE(m_queue->wait(0ms));
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
#if WG_ENABLE_STATS
            u64 count = 0;
            for (const PriorityStats& stats : m_async->get_stats().priorities) {
                count += stats.request_count;
                EXPECT_EQ(stats.queue_depth, 0u);
            }
            EXPECT_EQ(count, THREADS * PER_THREAD);
#endif
        }

        TEST_F(AsyncIoTest, ShutdownCompletesOutstandingRequests) {
            start({.thread_count = 2});
            constexpr usize COUNT = 100;
            constexpr usize SIZE  = 256 << 10;

            // Both threads read at the same time, so each request needs its own destination.
            Bytes data(COUNT * SIZE);
            for (usize i = 0; i < COUNT; ++i) {
                ASSERT_TRUE(m_async->submit(make_read(Span<byte>(data).subspan(i * SIZE, SIZE))));
            }
            m_async->shutdown();
            for (const Completion& result : collect(COUNT)) {
                EXPECT_TRUE(result.status.is_ok() || result.status == StatusCode::Cancelled);
            }
        }

        TEST_F(AsyncIoTest, RegistersServices) {
            di::ServiceRegistry registry(m_allocator);
            ASSERT_TRUE(registry.initialize({}));
            register_services(registry, {.max_files = 4}, {.thread_count = 2, .max_requests = 16});
            registry.require<FileSystem>();
            registry.require<AsyncIo>();
            di::ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(registry));
            di::ServiceLifecycle lifecycle(m_allocator);
            ASSERT_TRUE(lifecycle.initialize(registry, container));
            ASSERT_TRUE(container.get<FileSystem>().add_root({.name = "user", .folder = m_folder}));
            ASSERT_TRUE(container.get<AsyncIo>().submit(OpenDesc{.path = "user:/data", .queue = m_queue.get()}));
            drain(*m_queue, container.get<FileSystem>());
        }

        TEST_F(AsyncIoTest, ValidatesConfiguration) {
            EXPECT_EQ(m_async->initialize({.thread_count = 1}), StatusCode::InvalidArgument);
            EXPECT_EQ(m_async->initialize({.max_requests = 0}), StatusCode::InvalidArgument);
        }

    } // namespace
} // namespace wmoge::io::test
