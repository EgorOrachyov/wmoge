// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/platform/system_paths.hpp>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace wmoge::io::test {

    using Bytes = std::vector<byte>;

    inline Bytes make_bytes(usize size) {
        Bytes data(size);
        u32   value = 1;
        for (byte& item : data) {
            value = value * 1'664'525 + 1'013'904'223;
            item  = static_cast<byte>(value >> 24);
        }
        return data;
    }

    inline Span<const byte> as_data(StringView text) {
        return std::as_bytes(Span<const char>(text.data(), text.size()));
    }

    class TextSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            text.append(message.text);
            text.push_back('\n');
        }

        std::string text;
    };

    /**
     * @brief Provides a writable and a read-only root and verifies returned storage.
     * Each test has a fixed folder beside the executable that persists between runs. Tests remove what later runs
     * expect to be absent.
     */
    class IoTest : public ::testing::Test {
    protected:
        void SetUp() override {
            m_sequence = memory::get_allocation_sequence();
            ASSERT_TRUE(log::initialize({m_allocator, m_sink}));

            char       buffer[MAX_PATH_SIZE + 1];
            const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
            ASSERT_TRUE(folder.is_ok());
            m_folder = std::string(folder.value()) + "/wmoge_io_tests_data/"
                       + ::testing::UnitTest::GetInstance()->current_test_info()->name();

            ASSERT_TRUE(m_files.initialize({.max_files = 16}));
            ASSERT_TRUE(m_files.add_root(
                {.name = "user", .folder = m_folder, .access = RootAccess::ReadWrite, .create_if_missing = true}
            ));
            ASSERT_TRUE(m_files.add_root({.name = "engine", .folder = m_folder}));
        }

        void TearDown() override {
            m_files.shutdown();
            log::shutdown();
            EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
        }

        [[nodiscard]] std::string read_text(StringView path) {
            const Bytes data = read_all(path);
            return std::string(reinterpret_cast<const char*>(data.data()), data.size());
        }

        [[nodiscard]] Bytes read_all(StringView path) {
            const Result<FileHandle> file = m_files.open(path);
            EXPECT_TRUE(file.is_ok()) << path;
            if (!file) {
                return {};
            }
            Bytes data(m_files.get_size(file.value()));
            EXPECT_TRUE(m_files.read(file.value(), 0, data).is_ok());
            m_files.close(file.value());
            return data;
        }

        [[nodiscard]] usize count_entries(StringView path) {
            usize count = 0;
            EXPECT_TRUE(m_files.enumerate(path, [&](const FolderEntry&) { ++count; }).is_ok());
            return count;
        }

        [[nodiscard]] bool has_log(StringView text) {
            log::flush();
            return m_sink.text.find(text) != std::string::npos;
        }

        SystemAllocator m_allocator;
        TextSink        m_sink;
        FileSystem      m_files;
        std::string     m_folder;
        u64             m_sequence = 0;
    };

} // namespace wmoge::io::test
