// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_lifecycle.hpp>

#include <gtest/gtest.h>

#include <string>

namespace wmoge::di::test {

    /** @brief Counts live allocations and optionally rejects one of them. */
    class TestAllocator final : public Allocator {
    public:
        usize live    = 0;
        usize calls   = 0;
        usize fail_at = 0; ///< One-based call to reject, zero for none.

    private:
        void* try_allocate_impl(usize size, usize alignment, AllocationMeta meta) noexcept override {
            if (++calls == fail_at) {
                return nullptr;
            }

            void* ptr = m_system.try_allocate(size, alignment, meta);
            live += ptr != nullptr;
            return ptr;
        }

        void deallocate_impl(void* ptr) noexcept override {
            --live;
            m_system.deallocate(ptr);
        }

        SystemAllocator m_system;
    };

    class TextSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            text.append(message.text);
            text.push_back('\n');
        }

        std::string text;
    };

    /** @brief Records service events as text and verifies that every test returns its storage. */
    class ServiceTest : public ::testing::Test {
    protected:
        void SetUp() override {
            s_events.clear();
            ASSERT_TRUE(log::initialize({m_log_allocator, m_sink}));
            ASSERT_TRUE(m_registry.initialize({}));
        }

        void TearDown() override {
            m_registry.release();
            log::shutdown();
            EXPECT_EQ(m_allocator.live, 0u);
        }

        [[nodiscard]] const std::string& read_log() {
            log::flush();
            return m_sink.text;
        }

        [[nodiscard]] bool has_log(StringView text) { return read_log().find(text) != std::string::npos; }

    public:
        static inline std::string s_events;

    protected:
        SystemAllocator m_log_allocator;
        TextSink        m_sink;
        TestAllocator   m_allocator;
        ServiceRegistry m_registry{m_allocator};
    };

    inline void record(StringView event) {
        ServiceTest::s_events.append(event);
        ServiceTest::s_events.push_back(' ');
    }

} // namespace wmoge::di::test
