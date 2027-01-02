// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/jobs/job_graph.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/task.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

namespace wmoge::jobs::test {

    class TextSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            text.append(message.text);
            text.push_back('\n');
        }

        std::string text;
    };

    /** @brief Verifies that every test returns its storage. */
    class JobsTest : public ::testing::Test {
    protected:
        void SetUp() override {
            m_sequence = memory::get_allocation_sequence();
            ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
        }

        void TearDown() override {
            log::shutdown();
            EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
        }

        [[nodiscard]] bool has_log(StringView text) {
            log::flush();
            return m_sink.text.find(text) != std::string::npos;
        }

        SystemAllocator m_allocator;
        TextSink        m_sink;
        u64             m_sequence = 0;
    };

    /** @brief Owns the text and spans behind a description. */
    class GraphBuilder {
    public:
        explicit GraphBuilder(StringView name = "test")
            : m_name(name) {}

        JobNodeDesc& add(StringView name, std::vector<StringView> after = {}) {
            m_after.push_back(std::make_unique<std::vector<StringView>>(std::move(after)));
            m_nodes.push_back({.name = name, .after = *m_after.back()});
            return m_nodes.back();
        }

        [[nodiscard]] JobGraphDesc get() const { return {.name = m_name, .nodes = m_nodes}; }

    private:
        StringView                                            m_name;
        std::vector<JobNodeDesc>                              m_nodes;
        std::vector<std::unique_ptr<std::vector<StringView>>> m_after;
    };

    struct Mode {
        const char* name;
        WorkerMode  worker_mode;
        u32         frame_count;
        u32         background_count;
    };

    inline constexpr Mode MODES[] = {
        {"Serial", WorkerMode::Dedicated, 0, 0},
        {"Dedicated", WorkerMode::Dedicated, 3, 2},
        {"Shared", WorkerMode::Shared, 3, 1},
    };

    /** @brief Runs the same expectations with every worker configuration. */
    class JobModeTest : public JobsTest, public ::testing::WithParamInterface<Mode> {
    protected:
        void SetUp() override {
            JobsTest::SetUp();
            ASSERT_TRUE(m_system.initialize(get_desc()));
            ASSERT_TRUE(m_registry.initialize());
        }

        void TearDown() override {
            m_system.shutdown();
            m_registry_storage.reset();
            JobsTest::TearDown();
        }

        [[nodiscard]] static JobSystemDesc get_desc() {
            return {
                .worker_mode             = GetParam().worker_mode,
                .frame_worker_count      = GetParam().frame_count,
                .background_worker_count = GetParam().background_count,
            };
        }

        [[nodiscard]] static bool is_serial() { return GetParam().frame_count == 0; }

        JobSystem                    m_system;
        std::unique_ptr<JobRegistry> m_registry_storage = std::make_unique<JobRegistry>(m_allocator);
        JobRegistry&                 m_registry         = *m_registry_storage;
    };

    inline std::string get_mode_name(const ::testing::TestParamInfo<Mode>& info) {
        return info.param.name;
    }

} // namespace wmoge::jobs::test
