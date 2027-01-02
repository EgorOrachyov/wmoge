// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/path.hpp>

#include <gtest/gtest.h>

#include <string>

namespace wmoge::io {
    namespace {

        TEST(IoPath, SplitsValidPaths) {
            const Result<PathParts> parts = split_path("engine:/shaders/sky.hlsl");
            ASSERT_TRUE(parts.is_ok());
            EXPECT_EQ(parts.value().root, "engine");
            EXPECT_EQ(parts.value().location, "shaders/sky.hlsl");
            EXPECT_TRUE(split_path("user:/").value().location.empty());

            for (const StringView path : {
                     "a_2:/x",
                     "user:/Saves/Slot 1.sav",
                     "user:/.hidden",
                     "user:/...a",
                     "user:/\xD0\xBC\xD0\xB8\xD1\x80.txt",
                     "user:/console",
                     "user:/com",
                     "user:/com10",
                     "user:/nul_file",
                 }) {
                EXPECT_TRUE(is_valid_path(path)) << path;
            }
        }

        TEST(IoPath, RejectsUnsafePaths) {
            for (const StringView path : {
                     "",
                     "user",
                     "user:",
                     "user:x",
                     ":/x",
                     "/x",
                     "User:/x",
                     "1user:/x",
                     "us er:/x",
                     "C:/x",
                     "user:/..",
                     "user:/../x",
                     "user:/a/../x",
                     "user:/a/..",
                     "user:/.",
                     "user:/a/./b",
                     "user://a",
                     "user:/a//b",
                     "user:/a/",
                     "user:/a\\b",
                     "user:/..\\x",
                     "user:/a:b",
                     "user:/a:/b",
                     "user:/a\x01",
                     "user:/a\x7F",
                     "user:/a?",
                     "user:/a*",
                     "user:/a.",
                     "user:/.. /x",
                     "user:/a ",
                     "user:/con",
                     "user:/CON.txt",
                     "user:/a/Nul/b",
                     "user:/nul .txt",
                     "user:/com1",
                     "user:/LPT9.tar.gz",
                     "user:/COM\xC2\xB9",
                     "user:/conin$",
                     "user:/\xFF",
                     "user:/\xC0\xAE\xC0\xAE/x",
                 }) {
                EXPECT_FALSE(is_valid_path(path)) << path;
            }
            EXPECT_FALSE(is_valid_path(StringView("user:/a\0b", 9)));
        }

        TEST(IoPath, JoinsAndInspects) {
            char buffer[32];
            EXPECT_EQ(join_path("user:/", "a/b.txt", buffer).value(), "user:/a/b.txt");
            EXPECT_EQ(join_path("user:/a", "b.txt", buffer).value(), "user:/a/b.txt");
            for (const StringView location : {"../b", "/b", ""}) {
                EXPECT_EQ(join_path("user:/a", location, buffer).status(), StatusCode::InvalidArgument);
            }
            EXPECT_EQ(join_path("user:/a", std::string(23, 'b'), buffer).value().size(), 31u);
            EXPECT_EQ(join_path("user:/a", std::string(24, 'b'), buffer).status(), StatusCode::OutOfCapacity);

            EXPECT_EQ(get_file_name("user:/a/b.txt"), "b.txt");
            EXPECT_EQ(get_file_name("user:/"), "");
            EXPECT_EQ(get_parent_path("user:/a/b.txt"), "user:/a");
            EXPECT_EQ(get_parent_path("user:/a"), "user:/");
            EXPECT_EQ(get_parent_path("user:/"), "user:/");
            EXPECT_EQ(get_extension("user:/a.b/c.tar.gz"), "gz");
            EXPECT_EQ(get_extension("user:/a.b/c"), "");
            EXPECT_EQ(get_extension("user:/.hidden"), "");
        }

    } // namespace
} // namespace wmoge::io
