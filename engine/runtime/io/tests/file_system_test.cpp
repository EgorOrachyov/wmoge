// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "io_test_utils.hpp"

#include <wmoge/core/environment.hpp>
#include <wmoge/core/execution_context.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <utility>

namespace wmoge::io::test {
    namespace {

        using FileSystemTest      = IoTest;
        using FileSystemDeathTest = IoTest;

        TEST_F(FileSystemTest, RegistersRoots) {
            const std::string nested = m_folder + "/one/two";
            RootDesc          desc{.name = "nested", .folder = nested, .access = RootAccess::ReadWrite};
            EXPECT_EQ(m_files.add_root(desc), StatusCode::NotFound);
            desc.create_if_missing = true;
            EXPECT_TRUE(m_files.add_root(desc));
            EXPECT_EQ(m_files.get_info("user:/one/two").value().type, FileType::Folder);

            desc.name = "other";
            for (const StringView folder : {"", "relative/folder", "one"}) {
                desc.folder = folder;
                EXPECT_EQ(m_files.add_root(desc), StatusCode::InvalidArgument) << folder;
            }
            desc.folder = m_folder;
            desc.access = RootAccess::Read;
            EXPECT_EQ(m_files.add_root(desc), StatusCode::InvalidArgument);
            EXPECT_EQ(m_files.add_root({.name = "user", .folder = m_folder}), StatusCode::InvalidArgument);
            EXPECT_EQ(m_files.add_root({.name = "Upper", .folder = m_folder}), StatusCode::InvalidArgument);

            m_files.remove_root("nested");
            EXPECT_EQ(m_files.get_info("nested:/").status(), StatusCode::InvalidArgument);
            EXPECT_TRUE(m_files.remove_directory("user:/one/two"));
            EXPECT_TRUE(m_files.remove_directory("user:/one"));
        }

        TEST_F(FileSystemTest, LimitsRootCount) {
            for (usize i = 2; i < FileSystem::MAX_ROOTS; ++i) {
                ASSERT_TRUE(m_files.add_root({.name = "root_" + std::to_string(i), .folder = m_folder}));
            }
            EXPECT_EQ(m_files.add_root({.name = "last", .folder = m_folder}), StatusCode::OutOfCapacity);
        }

        TEST_F(FileSystemTest, WritesAndReads) {
            const Bytes data = make_bytes(100'000);
            for (const Durability durability : {Durability::Durable, Durability::Rebuildable}) {
                ASSERT_TRUE(m_files.write_file("user:/first/save/slot.sav", data, durability));
                EXPECT_TRUE(read_all("engine:/first/save/slot.sav") == data);
                ASSERT_TRUE(m_files.write_file("user:/first/save/slot.sav", as_data("new"), durability));
                EXPECT_EQ(read_text("user:/first/save/slot.sav"), "new");
            }
            EXPECT_EQ(count_entries("user:/first/save"), 1u);
            ASSERT_TRUE(m_files.write_file("user:/empty", {}));
            EXPECT_TRUE(read_all("user:/empty").empty());

            // Later runs create the folders again.
            EXPECT_TRUE(m_files.remove_file("user:/first/save/slot.sav"));
            EXPECT_TRUE(m_files.remove_directory("user:/first/save"));
            EXPECT_TRUE(m_files.remove_directory("user:/first"));
        }

        TEST_F(FileSystemTest, ReadsAtOffsets) {
            const Bytes data = make_bytes(1000);
            ASSERT_TRUE(m_files.write_file("user:/data", data));
            const FileHandle file = m_files.open("user:/data").value();
            EXPECT_EQ(m_files.get_size(file), 1000u);

            Bytes part(100);
            ASSERT_TRUE(m_files.read(file, 900, part));
            EXPECT_TRUE(std::equal(part.begin(), part.end(), data.begin() + 900));
            EXPECT_EQ(m_files.read(file, 901, part), StatusCode::EndOfData);
            EXPECT_EQ(m_files.read(file, 5000, part), StatusCode::EndOfData);
            EXPECT_TRUE(m_files.read(file, 5000, {}));
            EXPECT_TRUE(has_log("Cannot read 'user:/data': EndOfData"));

            m_files.close(file);
            EXPECT_EQ(m_files.read(file, 0, part), StatusCode::InvalidArgument);
        }

        TEST_F(FileSystemTest, ReadsOneFileFromManyThreads) {
            const Bytes data = make_bytes(1 << 20);
            ASSERT_TRUE(m_files.write_file("user:/data", data));
            const FileHandle         file = m_files.open("user:/data").value();
            std::vector<std::thread> threads;
            std::atomic<u32>         failures{0};
            for (usize t = 0; t < 8; ++t) {
                threads.emplace_back([&, t] {
                    Bytes part(4096);
                    for (usize i = 0; i < 500; ++i) {
                        const usize offset   = (t * 7919 + i * 104'729) % (data.size() - part.size());
                        const auto  expected = data.begin() + static_cast<isize>(offset);
                        const bool  is_ok =
                            m_files.read(file, offset, part).is_ok() && std::equal(part.begin(), part.end(), expected);
                        failures += is_ok ? 0 : 1;
                    }
                });
            }
            for (std::thread& thread : threads) {
                thread.join();
            }
            EXPECT_EQ(failures.load(), 0u);
            m_files.close(file);
        }

        TEST_F(FileSystemTest, TreatsAbsenceAsOrdinary) {
            EXPECT_EQ(m_files.open("user:/none").status(), StatusCode::NotFound);
            EXPECT_EQ(m_files.open("user:/none/none").status(), StatusCode::NotFound);
            EXPECT_EQ(m_files.get_info("user:/none").status(), StatusCode::NotFound);
            EXPECT_EQ(m_files.remove_file("user:/none"), StatusCode::NotFound);
            EXPECT_EQ(m_files.enumerate("user:/none", [](const FolderEntry&) {}), StatusCode::NotFound);
            log::flush();
            EXPECT_EQ(m_sink.text, "");
        }

        TEST_F(FileSystemTest, RejectsInvalidUse) {
            EXPECT_EQ(m_files.open("user:/../x").status(), StatusCode::InvalidArgument);
            EXPECT_EQ(m_files.open("other:/x").status(), StatusCode::InvalidArgument);
            EXPECT_EQ(m_files.open("user:/").status(), StatusCode::AccessDenied);
            EXPECT_EQ(m_files.write_file("engine:/x", {}), StatusCode::AccessDenied);
            EXPECT_EQ(m_files.open_writer("engine:/x", WriterMode::Create).status(), StatusCode::AccessDenied);
            EXPECT_EQ(m_files.create_directories("engine:/x"), StatusCode::AccessDenied);
            EXPECT_EQ(m_files.write_file("user:/", {}), StatusCode::InvalidArgument);
            EXPECT_EQ(m_files.remove_directory("user:/"), StatusCode::InvalidArgument);
            EXPECT_EQ(m_files.rename("user:/x", "engine:/y"), StatusCode::AccessDenied);
            EXPECT_TRUE(has_log("Cannot use the malformed path 'user:/../x'"));

            const std::string long_path = "user:/" + std::string(MAX_PATH_SIZE - 6, 'x');
            EXPECT_EQ(m_files.open(long_path).status(), StatusCode::OutOfCapacity);
            EXPECT_EQ(count_entries("user:/"), 0u);
        }

        TEST_F(FileSystemTest, ReportsInfo) {
            ASSERT_TRUE(m_files.write_file("user:/folder/file", make_bytes(123)));
            const FileInfo file = m_files.get_info("user:/folder/file").value();
            EXPECT_EQ(file.type, FileType::File);
            EXPECT_EQ(file.size, 123u);
            const auto now = std::chrono::system_clock::now().time_since_epoch();
            const i64  age = std::chrono::nanoseconds(now).count() - file.modified_time;
            EXPECT_LT(std::abs(age), 60'000'000'000);

            const FileInfo folder = m_files.get_info("user:/folder").value();
            EXPECT_EQ(folder.type, FileType::Folder);
            EXPECT_EQ(folder.size, 0u);
            EXPECT_EQ(m_files.get_info("user:/").value().type, FileType::Folder);
        }

        TEST_F(FileSystemTest, ManagesFolders) {
            constexpr StringView CYRILLIC = "user:/a/\xD0\xBC\xD0\xB8\xD1\x80";
            ASSERT_TRUE(m_files.create_directories("user:/a/b/c"));
            ASSERT_TRUE(m_files.create_directories("user:/a/b/c"));
            ASSERT_TRUE(m_files.write_file("user:/a/x", as_data("x")));
            ASSERT_TRUE(m_files.write_file(CYRILLIC, as_data("four")));
            EXPECT_FALSE(m_files.create_directories("user:/a/x"));
            EXPECT_FALSE(m_files.write_file("user:/a/x/y", {}));

            std::vector<std::string> names;
            ASSERT_TRUE(m_files.enumerate("user:/a", [&](const FolderEntry& entry) {
                EXPECT_EQ(entry.info.type, entry.name == "b" ? FileType::Folder : FileType::File);
                names.push_back(std::string(entry.name) + ":" + std::to_string(entry.info.size));
            }));
            std::ranges::sort(names);
            EXPECT_EQ(names, (std::vector<std::string>{"b:0", "x:1", std::string(get_file_name(CYRILLIC)) + ":4"}));

            EXPECT_EQ(m_files.remove_directory("user:/a"), StatusCode::AccessDenied);
            EXPECT_TRUE(m_files.remove_directory("user:/a/b/c"));
            EXPECT_TRUE(m_files.rename("user:/a/b", "user:/moved"));
            EXPECT_TRUE(m_files.remove_file("user:/a/x"));
            EXPECT_TRUE(m_files.remove_file(CYRILLIC));
            EXPECT_EQ(count_entries("user:/a"), 0u);
            EXPECT_TRUE(m_files.remove_directory("user:/a"));
            EXPECT_TRUE(m_files.remove_directory("user:/moved"));
            EXPECT_EQ(count_entries("user:/"), 0u);
        }

        TEST_F(FileSystemTest, RenameReplacesFiles) {
            ASSERT_TRUE(m_files.write_file("user:/a", as_data("a")));
            ASSERT_TRUE(m_files.write_file("user:/b", as_data("b")));
            ASSERT_TRUE(m_files.rename("user:/a", "user:/b"));
            EXPECT_EQ(read_text("user:/b"), "a");
            EXPECT_EQ(count_entries("user:/"), 1u);
        }

        TEST_F(FileSystemTest, FailedReplacementKeepsTheOriginal) {
            // The path of the file fits the limit, but the longer name of the temporary file does not.
            constexpr usize MAX_SEGMENT = 100;
            std::string     path        = "user:";
            for (usize left = MAX_PATH_SIZE - m_folder.size() - 4; left >= 2;) {
                const usize size = std::min(left, MAX_SEGMENT) - 1;
                path += "/" + std::string(size, 'd');
                left -= size + 1;
            }
            path += "/f";
            {
                Result<FileWriter> writer = m_files.open_writer(path, WriterMode::Create);
                ASSERT_TRUE(writer.is_ok());
                ASSERT_TRUE(writer.value().write(as_data("original")));
            }
            EXPECT_EQ(m_files.write_file(path, as_data("replacement")), StatusCode::OutOfCapacity);
            EXPECT_EQ(read_text(path), "original");

            // A folder cannot be replaced, and the temporary file disappears.
            ASSERT_TRUE(m_files.write_file("user:/folder/file", as_data("kept")));
            const usize count = count_entries("user:/");
            EXPECT_FALSE(m_files.write_file("user:/folder", as_data("replacement")));
            EXPECT_EQ(count_entries("user:/"), count);
            EXPECT_EQ(read_text("user:/folder/file"), "kept");
        }

        TEST_F(FileSystemTest, ReplacesOpenFiles) {
            ASSERT_TRUE(m_files.write_file("user:/a", as_data("old")));
            const FileHandle file = m_files.open("user:/a").value();
            EXPECT_TRUE(m_files.write_file("user:/a", as_data("new")));
            char old[3]{};
            EXPECT_TRUE(m_files.read(file, 0, std::as_writable_bytes(Span<char>(old))));
            EXPECT_EQ(StringView(old, 3), "old");
            m_files.close(file);
            EXPECT_EQ(read_text("user:/a"), "new");
        }

        TEST_F(FileSystemTest, WriterCreatesAndAppends) {
            constexpr StringView PATH    = "user:/logs/today.log";
            Result<FileWriter>   created = m_files.open_writer(PATH, WriterMode::Create);
            ASSERT_TRUE(created.is_ok());
            FileWriter writer = std::move(created).value();
            EXPECT_TRUE(writer.write(as_data("one ")));
            EXPECT_TRUE(writer.flush());
            EXPECT_TRUE(writer.write(as_data("two ")));
            EXPECT_EQ(m_files.open_writer(PATH, WriterMode::Append).status(), StatusCode::AccessDenied);
            EXPECT_EQ(read_text(PATH), "one two ");
            EXPECT_TRUE(writer.close());
            EXPECT_FALSE(writer.is_open());
            EXPECT_TRUE(writer.close());

            writer = m_files.open_writer(PATH, WriterMode::Append).value();
            EXPECT_TRUE(writer.write(as_data("three")));
            EXPECT_TRUE(writer.close());
            EXPECT_EQ(read_text(PATH), "one two three");

            writer = m_files.open_writer(PATH, WriterMode::Create).value();
            EXPECT_TRUE(writer.close());
            EXPECT_EQ(read_text(PATH), "");
        }

        TEST_F(FileSystemTest, LimitsOpenFiles) {
            ASSERT_TRUE(m_files.write_file("user:/a", {}));
            std::vector<FileHandle> files;
            for (u32 i = 0; i < 15; ++i) {
                files.push_back(m_files.open("user:/a").value());
            }
            FileWriter writer = m_files.open_writer("user:/b", WriterMode::Create).value();
            EXPECT_EQ(m_files.open("user:/a").status(), StatusCode::OutOfCapacity);
            EXPECT_TRUE(writer.close());
            files.push_back(m_files.open("user:/a").value());
            for (const FileHandle file : files) {
                m_files.close(file);
            }
        }

        TEST_F(FileSystemTest, ChecksCaseInDevelopment) {
            ASSERT_TRUE(m_files.write_file("user:/Folder/File.txt", as_data("x")));
            for (const StringView path : {"user:/folder/File.txt", "user:/Folder/file.TXT"}) {
#if WG_PLATFORM_LINUX || WG_ENABLE_NON_RETAIL
                EXPECT_EQ(m_files.open(path).status(), StatusCode::NotFound);
                EXPECT_EQ(m_files.get_info(path).status(), StatusCode::NotFound);
#else
                EXPECT_EQ(read_text(path), "x");
                EXPECT_TRUE(m_files.get_info(path).is_ok());
#endif
            }
#if !WG_PLATFORM_LINUX && WG_ENABLE_NON_RETAIL
            EXPECT_TRUE(has_log("The case of 'user:/folder/File.txt' differs from the stored 'Folder/File.txt'"));
#endif
            EXPECT_EQ(read_text("user:/Folder/File.txt"), "x");
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(FileSystemTest, FlagsForbiddenBlockingCalls) {
            const ExecutionScope frame({.allow_blocking_io = false});
            EXPECT_EQ(m_files.get_info("user:/x").status(), StatusCode::NotFound);
            EXPECT_TRUE(has_log("Work that must not block tries to inspect 'user:/x'"));
        }
#endif

        TEST_F(FileSystemDeathTest, EnforcesLifetimes) {
            ASSERT_TRUE(m_files.write_file("user:/a", {}));
            const FileHandle file = m_files.open("user:/a").value();
            EXPECT_EXIT(m_files.remove_root("user"), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            m_files.close(file);
            EXPECT_EXIT(m_files.close(file), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            m_files.remove_root("user");
        }

    } // namespace
} // namespace wmoge::io::test
