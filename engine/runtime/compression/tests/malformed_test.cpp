// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "compression_test_utils.hpp"

#include <gtest/gtest.h>

namespace wmoge::compression::test {
    namespace {

        // Buffers have exact sizes, so a sanitizer build detects any access outside the spans.

        TEST(CompressionMalformed, RejectsWrongOriginalSize) {
            const Bytes source = make_compressible(3000);
            for (const Compressor& compressor : COMPRESSORS) {
                const Bytes packed = pack(compressor, Codec::Lz4, source);
                for (const usize size : {usize{0}, usize{1}, source.size() - 1, source.size() + 1, usize{100'000}}) {
                    Bytes destination(size);
                    EXPECT_EQ(decompress(Codec::Lz4, packed, destination), StatusCode::CorruptData) << size;
                }
            }
            Bytes destination(source.size() + 1);
            EXPECT_EQ(decompress(Codec::None, source, destination), StatusCode::CorruptData);
        }

        TEST(CompressionMalformed, RejectsTruncatedBlocks) {
            const Bytes source = make_compressible(3000);
            const Bytes packed = pack(COMPRESSORS[0], Codec::Lz4, source);
            for (usize size = 0; size < packed.size(); ++size) {
                const Bytes truncated(packed.begin(), packed.begin() + static_cast<isize>(size));
                Bytes       destination(source.size());
                ASSERT_EQ(decompress(Codec::Lz4, truncated, destination), StatusCode::CorruptData) << size;
            }
        }

        TEST(CompressionMalformed, RejectsKnownBadBlocks) {
            const Bytes blocks[] = {
                // Match offset of zero.
                {byte{0x10}, byte{1}, byte{0}, byte{0}, byte{0x50}, byte{1}, byte{2}, byte{3}, byte{4}, byte{5}},
                // Match before the start of the destination.
                {byte{0x10}, byte{1}, byte{0xFF}, byte{0xFF}, byte{0x50}, byte{1}, byte{2}, byte{3}, byte{4}, byte{5}},
                // Literal length that never ends.
                Bytes(64, byte{0xFF}),
                // Literals beyond the end of the block.
                {byte{0xE0}, byte{1}},
            };
            for (const Bytes& block : blocks) {
                Bytes destination(64);
                EXPECT_EQ(decompress(Codec::Lz4, block, destination), StatusCode::CorruptData);
            }
        }

        TEST(CompressionMalformed, StaysInsideBuffersForDamagedBlocks) {
            // Some damage decodes to the right size, so only the status set and memory safety are checked.
            Random random(3, 4);
            for (const usize size : {40u, 700u, 9000u}) {
                const Bytes packed = pack(COMPRESSORS[0], Codec::Lz4, make_compressible(size));
                for (int i = 0; i < 3000; ++i) {
                    Bytes     damaged = packed;
                    const u32 changes = 1 + random.next_u32(4);
                    for (u32 j = 0; j < changes; ++j) {
                        damaged[random.next_u32(static_cast<u32>(damaged.size()))] =
                            static_cast<byte>(random.next_u32(256));
                    }
                    Bytes        destination(size);
                    const Status status = decompress(Codec::Lz4, damaged, destination);
                    ASSERT_TRUE(status.is_ok() || status == StatusCode::CorruptData);
                }
            }
        }

        TEST(CompressionMalformed, StaysInsideBuffersForNoise) {
            Random random(5, 6);
            for (int i = 0; i < 5000; ++i) {
                const Bytes  noise = make_noise(1 + random.next_u32(300));
                Bytes        destination(1 + random.next_u32(2000));
                const Status status = decompress(Codec::Lz4, noise, destination);
                ASSERT_TRUE(status.is_ok() || status == StatusCode::CorruptData);
            }
        }

    } // namespace
} // namespace wmoge::compression::test
