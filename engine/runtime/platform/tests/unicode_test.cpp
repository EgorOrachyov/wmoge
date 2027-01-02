// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/unicode.hpp>

#include <gtest/gtest.h>

namespace wmoge::platform {
    namespace {

        constexpr StringView          UTF8  = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
        constexpr std::u16string_view UTF16 = u"A\u00E9\u20AC\xD83D\xDE00";

        TEST(PlatformUnicode, ConvertsEveryEncodedLength) {
            char16_t   wide[8];
            char       narrow[16];
            const auto utf16 = convert_to_utf16(UTF8, wide);
            const auto utf8  = convert_to_utf8(UTF16, narrow);
            ASSERT_TRUE(utf16);
            ASSERT_TRUE(utf8);
            EXPECT_TRUE(utf16.value() == UTF16);
            EXPECT_EQ(utf8.value(), UTF8);
            EXPECT_EQ(wide[UTF16.size()], u'\0');
            EXPECT_EQ(narrow[UTF8.size()], '\0');
        }

        TEST(PlatformUnicode, RequiresRoomForTheTerminator) {
            char16_t wide[5];
            char     narrow[10];
            EXPECT_EQ(convert_to_utf16(UTF8, wide).status(), StatusCode::OutOfCapacity);
            EXPECT_EQ(convert_to_utf8(UTF16, narrow).status(), StatusCode::OutOfCapacity);
            EXPECT_EQ(convert_to_utf16({}, {}).status(), StatusCode::OutOfCapacity);
            EXPECT_TRUE(convert_to_utf16({}, Span<char16_t>{wide, 1}));
        }

        TEST(PlatformUnicode, RejectsMalformedInput) {
            const StringView invalid[] = {
                "\x80",             // Lone continuation.
                "\xC3",             // Missing continuation.
                "\xC0\xAF",         // Overlong slash.
                "\xE0\x80\xAF",     // Overlong slash.
                "\xED\xA0\x80",     // Surrogate.
                "\xF4\x90\x80\x80", // Above U+10FFFF.
                "\xFF",
                "\xE2\x82X",
            };
            char16_t wide[8];
            for (const StringView text : invalid) {
                EXPECT_FALSE(is_valid_utf8(text));
                EXPECT_EQ(convert_to_utf16(text, wide).status(), StatusCode::InvalidArgument);
            }

            char           narrow[8];
            const char16_t lone_lead[]  = {0xD83D, u'A'};
            const char16_t lone_trail[] = {0xDE00};
            EXPECT_EQ(convert_to_utf8({lone_lead, 1}, narrow).status(), StatusCode::InvalidArgument);
            EXPECT_EQ(convert_to_utf8({lone_lead, 2}, narrow).status(), StatusCode::InvalidArgument);
            EXPECT_EQ(convert_to_utf8({lone_trail, 1}, narrow).status(), StatusCode::InvalidArgument);
        }

        TEST(PlatformUnicode, TruncatesBetweenCharacters) {
            EXPECT_EQ(truncate_utf8(UTF8, 100), UTF8);
            EXPECT_EQ(truncate_utf8(UTF8, 9), "A\xC3\xA9\xE2\x82\xAC");
            EXPECT_EQ(truncate_utf8(UTF8, 2), "A");
            EXPECT_EQ(truncate_utf8(UTF8, 0), "");
        }

    } // namespace
} // namespace wmoge::platform
