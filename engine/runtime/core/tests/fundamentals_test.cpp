// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/environment.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/numeric.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <gtest/gtest.h>

#include <limits>

namespace wmoge {
    namespace {

        static_assert(WG_PLATFORM_WINDOWS + WG_PLATFORM_LINUX + WG_PLATFORM_MACOS == 1);
        static_assert(WG_ARCH_X64 + WG_ARCH_ARM64 == 1);
        static_assert(WG_COMPILER_MSVC + WG_COMPILER_CLANG + WG_COMPILER_GCC == 1);
        static_assert(WG_ABI_MSVC + WG_ABI_ITANIUM == 1);
        static_assert(WG_ABI_MSVC == WG_PLATFORM_WINDOWS);
        static_assert(!WG_COMPILER_APPLE_CLANG || WG_COMPILER_CLANG);
        static_assert(WG_ARCH_X64 ? WG_HAS_SSE2 : WG_HAS_NEON);
        static_assert(Span<const byte, 4>::extent == 4);
        static_assert(Span<const byte>::extent == std::dynamic_extent);
        static_assert(Optional<StringView>("core").value_or("").size() == 4);

        enum class Access : u8 {
            None  = 0,
            Read  = 1,
            Write = 2,
        };

        using Permissions          = Flags<Access>;
        constexpr Permissions BOTH = Permissions(Access::Read) | Access::Write;
        static_assert(sizeof(Permissions) == sizeof(Access));
        static_assert(BOTH.has_all(Access::Read) && BOTH.has(Access::Write));
        static_assert((BOTH ^ Access::Read) == Access::Write);

        TEST(CoreFlags, PreservesUnrelatedBits) {
            Permissions flags = Permissions::from_bits(0x80);
            flags.set(Access::Read);
            EXPECT_TRUE(flags.has_any(BOTH));
            EXPECT_FALSE(flags.has_all(BOTH));
            EXPECT_FALSE(flags.has(Access::None));
            flags |= Access::Write;
            EXPECT_EQ(flags & BOTH, BOTH);
            flags.remove(BOTH);
            EXPECT_EQ(flags.bits(), 0x80);
            flags.clear();
            EXPECT_TRUE(flags.empty());
        }

        TEST(CoreNumeric, ChecksSizeArithmeticWithoutChangingOutputOnFailure) {
            constexpr usize MAX_SIZE = (std::numeric_limits<usize>::max)();
            usize           result   = 17;
            EXPECT_FALSE(try_add<usize>(MAX_SIZE, 1, result));
            EXPECT_EQ(result, 17u);
            EXPECT_FALSE(try_subtract<usize>(0, 1, result));
            EXPECT_EQ(result, 17u);
            EXPECT_FALSE(try_multiply<usize>(MAX_SIZE / 2 + 1, 2, result));
            EXPECT_EQ(result, 17u);
            EXPECT_TRUE(try_add<usize>(MAX_SIZE - 1, 1, result));
            EXPECT_EQ(result, MAX_SIZE);
            EXPECT_TRUE(try_multiply<usize>(result, 0, result));
            EXPECT_EQ(result, 0u);
        }

        TEST(CoreNumeric, ChecksSmallIntegersAndSignedConversions) {
            u8 value = 0;
            EXPECT_TRUE(try_multiply<u8>(15, 17, value));
            EXPECT_FALSE(try_add<u8>(value, 1, value));
            EXPECT_FALSE(try_narrow(-1, value));
            EXPECT_FALSE(try_narrow(256u, value));
            EXPECT_EQ(value, 255);
            i8 small = 0;
            EXPECT_TRUE(try_narrow(-128, small));
            EXPECT_FALSE(try_narrow(value, small));
            EXPECT_EQ(small, -128);
        }

        static_assert([] {
            usize result = 0;
            return try_align_up(17, 16, result) && result == 32 && try_align_down(17, 16, result) && result == 16;
        }());

        TEST(CoreAlignment, ChecksAddressesAndBoundaries) {
            alignas(64) byte data[64]{};
            EXPECT_TRUE(is_aligned(data, 64));
            EXPECT_FALSE(is_aligned(data + 1, 64));
            EXPECT_TRUE(is_aligned(0, 1));
            EXPECT_FALSE(is_aligned(12, 3));
            constexpr usize MAX_SIZE = (std::numeric_limits<usize>::max)();
            usize           result   = 42;
            EXPECT_FALSE(try_align_up(MAX_SIZE, 2, result));
            EXPECT_FALSE(try_align_down(6, 0, result));
            EXPECT_FALSE(try_align_up(6, 3, result));
            EXPECT_EQ(result, 42u);
            EXPECT_TRUE(try_align_down(MAX_SIZE, 8, result));
            EXPECT_EQ(result, MAX_SIZE - 7);
            EXPECT_TRUE(try_align_up(result, 8, result));
            EXPECT_EQ(result, MAX_SIZE - 7);
        }

    } // namespace
} // namespace wmoge
