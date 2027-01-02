// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/config.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/command_line.hpp>
#include <wmoge/platform/dynamic_library.hpp>
#include <wmoge/platform/system_info.hpp>
#include <wmoge/platform/system_paths.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <utility>

namespace wmoge::platform {
    namespace {

        bool is_absolute(StringView path) {
            return WG_PLATFORM_WINDOWS ? path.size() > 2 && path[1] == ':' && path[2] == '/' : path.starts_with('/');
        }

        TEST(PlatformPaths, ReturnsNormalizedAbsoluteFolders) {
            for (const KnownFolder folder :
                 {KnownFolder::Executable, KnownFolder::UserData, KnownFolder::UserCache, KnownFolder::Temporary}) {
                char       buffer[1025];
                const auto path = get_known_path(folder, buffer);
                ASSERT_TRUE(path);
                EXPECT_TRUE(is_absolute(path.value())) << path.value();
                EXPECT_EQ(path.value().find('\\'), StringView::npos);
                EXPECT_FALSE(path.value().ends_with('/'));
                EXPECT_EQ(path.value().data()[path.value().size()], '\0');

                const usize size = path.value().size();
                char        exact[1025];
                EXPECT_TRUE(get_known_path(folder, {exact, size + 1}));
                EXPECT_EQ(get_known_path(folder, {exact, size}).status(), StatusCode::OutOfCapacity);
            }
        }

        TEST(PlatformPaths, ResolvesPathsAgainstTheWorkingDirectory) {
            char       folder[1025];
            char       buffer[1025];
            const auto base = get_absolute_path(".", folder);
            ASSERT_TRUE(base);
            EXPECT_TRUE(is_absolute(base.value()));

            const auto child = get_absolute_path("projects/caf\xC3\xA9/", buffer);
            ASSERT_TRUE(child);
            EXPECT_TRUE(child.value().ends_with("/projects/caf\xC3\xA9")) << child.value();

            char       again[1025];
            const auto same = get_absolute_path(child.value(), again);
            ASSERT_TRUE(same);
            EXPECT_EQ(same.value(), child.value());
            EXPECT_EQ(get_absolute_path("", buffer).status(), StatusCode::InvalidArgument);
            EXPECT_EQ(get_absolute_path("projects", {buffer, 4}).status(), StatusCode::OutOfCapacity);
        }

        TEST(PlatformCommandLine, ReturnsTerminatedArguments) {
            SystemAllocator   allocator;
            CommandLine       command_line(allocator);
            const char* const arguments[] = {"program", "", "caf\xC3\xA9"};
            ASSERT_TRUE(command_line.initialize(3, arguments));
            ASSERT_FALSE(command_line.arguments().empty());
            if constexpr (!WG_PLATFORM_WINDOWS) {
                ASSERT_EQ(command_line.arguments().size(), 3);
                EXPECT_EQ(command_line.arguments()[1], "");
                EXPECT_EQ(command_line.arguments()[2], "caf\xC3\xA9");
            }

            for (const StringView argument : command_line.arguments()) {
                EXPECT_EQ(argument.data()[argument.size()], '\0');
            }
        }

        TEST(PlatformSystemInfo, ReportsConsistentCounts) {
            const SystemInfo info = get_system_info();
            EXPECT_GT(info.performance_core_count, 0);
            EXPECT_LE(info.performance_core_count, info.physical_core_count);
            EXPECT_LE(info.physical_core_count, info.logical_core_count);
            EXPECT_GT(info.total_memory, 0);
        }

        TEST(PlatformClock, WaitsAtLeastUntilTheRequestedTime) {
            const TimePoint target = Clock::now() + std::chrono::milliseconds(3);
            sleep_until(target);
            EXPECT_GE(Clock::now(), target);
            sleep_until(target);
            static_assert(to_seconds(std::chrono::milliseconds(1500)) == 1.5);
        }

        TEST(PlatformDynamicLibrary, RequiresAbsolutePath) {
            EXPECT_EQ(DynamicLibrary::load("relative/library").status(), StatusCode::InvalidArgument);
            EXPECT_EQ(DynamicLibrary::load("").status(), StatusCode::InvalidArgument);

            char       buffer[1025];
            const auto folder = get_known_path(KnownFolder::Executable, buffer);
            ASSERT_TRUE(folder);
            buffer[folder.value().size()] = '/';
            EXPECT_EQ(DynamicLibrary::load({buffer, folder.value().size() + 1}).status(), StatusCode::SystemError);
            buffer[folder.value().size() + 1] = 'x';
            EXPECT_EQ(DynamicLibrary::load({buffer, folder.value().size() + 2}).status(), StatusCode::NotFound);
        }

#if WG_PLATFORM_WINDOWS
        TEST(PlatformDynamicLibrary, FindsExportedSymbols) {
            auto library = DynamicLibrary::load("C:/Windows/System32/version.dll");
            ASSERT_TRUE(library);
            DynamicLibrary owner = std::move(library).value();
            EXPECT_NE(owner.find_symbol("GetFileVersionInfoW"), nullptr);
            EXPECT_EQ(owner.find_symbol("wmoge_missing_symbol"), nullptr);
            EXPECT_EQ(library.value().find_symbol("GetFileVersionInfoW"), nullptr);
            owner.keep_loaded();
            EXPECT_EQ(owner.find_symbol("GetFileVersionInfoW"), nullptr);
        }
#endif

    } // namespace
} // namespace wmoge::platform
