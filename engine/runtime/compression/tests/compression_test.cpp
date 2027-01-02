// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "compression_test_utils.hpp"

#include <gtest/gtest.h>

namespace wmoge::compression::test {
    namespace {

        constexpr Codec UNKNOWN_CODEC = static_cast<Codec>(200);

        TEST(Compression, KeepsPersistentCodecValues) {
            static_assert(sizeof(Codec) == 1);
            static_assert(static_cast<u8>(Codec::None) == 0);
            static_assert(static_cast<u8>(Codec::Lz4) == 1);
        }

        TEST(Compression, RoundTrips) {
            for (const Compressor& compressor : COMPRESSORS) {
                for (const usize size : {1u, 2u, 12u, 13u, 64u, 255u, 4096u, 65'535u, 65'536u, 65'537u, 262'144u}) {
                    SCOPED_TRACE(::testing::Message() << compressor.name << " of " << size);
                    for (const Bytes& source : {make_compressible(size), make_noise(size)}) {
                        const Bytes packed = pack(compressor, Codec::Lz4, source);
                        ASSERT_FALSE(packed.empty());
                        Bytes restored(size);
                        ASSERT_EQ(decompress(Codec::Lz4, packed, restored), StatusCode::Ok);
                        EXPECT_TRUE(restored == source);
                    }
                }
            }
        }

        TEST(Compression, ShrinksRepetitiveData) {
            const Bytes source = make_compressible(262'144);
            usize       last   = source.size();
            for (const Compressor& compressor : COMPRESSORS) {
                const usize size = pack(compressor, Codec::Lz4, source).size();
                EXPECT_GT(size, 0u);
                EXPECT_LT(size, last) << compressor.name;
                last = size;
            }
        }

        TEST(Compression, StoresIncompressibleDataAsNone) {
            const Bytes source = make_noise(4096);
            for (const Compressor& compressor : COMPRESSORS) {
                SCOPED_TRACE(compressor.name);
                Bytes workspace(compressor.get_workspace(Codec::Lz4));
                Bytes smaller(source.size() - 1);
                EXPECT_EQ(compressor.run(Codec::Lz4, source, smaller, workspace).status(), StatusCode::OutOfCapacity);

                Bytes stored(source.size());
                EXPECT_EQ(compressor.run(Codec::None, source, stored, {}).value(), source.size());
                Bytes restored(source.size());
                EXPECT_EQ(decompress(Codec::None, stored, restored), StatusCode::Ok);
                EXPECT_TRUE(restored == source);
            }
        }

        TEST(Compression, AcceptsExactDestinationAndRejectsSmaller) {
            const Bytes source = make_compressible(5000);
            for (const Compressor& compressor : COMPRESSORS) {
                SCOPED_TRACE(compressor.name);
                Bytes       workspace(compressor.get_workspace(Codec::Lz4));
                const usize needed = pack(compressor, Codec::Lz4, source).size();
                ASSERT_GT(needed, 0u);
                for (usize size = 0; size <= needed + 16; ++size) {
                    Bytes               destination(size);
                    const Result<usize> result = compressor.run(Codec::Lz4, source, destination, workspace);
                    if (result.is_error()) {
                        ASSERT_EQ(result.status(), StatusCode::OutOfCapacity);
                        // LZ4 checks its limit conservatively and may ask for a few spare bytes.
                        ASSERT_LT(size, needed + 16);
                        continue;
                    }
                    ASSERT_LE(result.value(), size);
                    Bytes restored(source.size());
                    ASSERT_EQ(
                        decompress(Codec::Lz4, Span<const byte>(destination).first(result.value()), restored),
                        StatusCode::Ok
                    );
                    ASSERT_TRUE(restored == source);
                }
                Bytes too_small(source.size() - 1);
                EXPECT_EQ(compressor.run(Codec::None, source, too_small, {}).status(), StatusCode::OutOfCapacity);
            }
        }

        TEST(Compression, ReusesDirtyWorkspace) {
            const Bytes source = make_compressible(20'000);
            for (const Compressor& compressor : COMPRESSORS) {
                SCOPED_TRACE(compressor.name);
                const Bytes expected = pack(compressor, Codec::Lz4, source);
                Bytes       workspace(compressor.get_workspace(Codec::Lz4) + 64, byte{0xCD});
                Bytes       packed(get_max_compressed_size(Codec::Lz4, source.size()).value());
                for (int i = 0; i < 2; ++i) {
                    const Result<usize> size = compressor.run(Codec::Lz4, source, packed, workspace);
                    ASSERT_TRUE(size.is_ok());
                    EXPECT_TRUE(Bytes(packed.begin(), packed.begin() + static_cast<isize>(size.value())) == expected);
                }
            }
        }

        TEST(Compression, HandlesEmptyInputAsNoneOnly) {
            EXPECT_EQ(decompress(Codec::None, {}, {}), StatusCode::Ok);
            EXPECT_EQ(decompress(Codec::Lz4, {}, {}), StatusCode::CorruptData);
            EXPECT_EQ(get_max_compressed_size(Codec::None, 0).value(), 0u);
            EXPECT_EQ(get_max_compressed_size(Codec::Lz4, 0).status(), StatusCode::InvalidArgument);
            for (const Compressor& compressor : COMPRESSORS) {
                Bytes workspace(compressor.get_workspace(Codec::Lz4));
                Bytes destination(16);
                EXPECT_EQ(compressor.run(Codec::None, {}, {}, {}).value(), 0u);
                EXPECT_EQ(compressor.run(Codec::Lz4, {}, destination, workspace).status(), StatusCode::InvalidArgument);
            }
        }

        TEST(Compression, RejectsUnknownCodecs) {
            const Bytes source(16);
            Bytes       destination(16);
            EXPECT_EQ(decompress(UNKNOWN_CODEC, source, destination), StatusCode::VersionMismatch);
            EXPECT_EQ(get_max_compressed_size(UNKNOWN_CODEC, 16).status(), StatusCode::VersionMismatch);
            for (const Compressor& compressor : COMPRESSORS) {
                EXPECT_EQ(compressor.get_workspace(UNKNOWN_CODEC), 0u);
                EXPECT_EQ(compressor.run(UNKNOWN_CODEC, source, destination, {}).status(), StatusCode::VersionMismatch);
            }
        }

        TEST(Compression, RejectsUnsuitableWorkspace) {
            const Bytes source = make_compressible(1000);
            Bytes       destination(2000);
            for (const Compressor& compressor : COMPRESSORS) {
                SCOPED_TRACE(compressor.name);
                const usize size = compressor.get_workspace(Codec::Lz4);
                Bytes       workspace(size + 16);
                const auto  run = [&](Span<byte> memory) {
                    return compressor.run(Codec::Lz4, source, destination, memory).status();
                };
                EXPECT_EQ(run({}), StatusCode::InvalidArgument);
                EXPECT_EQ(run(Span<byte>(workspace).first(size - 1)), StatusCode::InvalidArgument);
                EXPECT_EQ(run(Span<byte>(workspace).subspan(1, size)), StatusCode::InvalidArgument);
                EXPECT_EQ(run(Span<byte>(workspace).first(size)), StatusCode::Ok);
            }
        }

        TEST(Compression, EnforcesBlockLimit) {
            EXPECT_EQ(get_max_compressed_size(Codec::None, MAX_BLOCK_SIZE).value(), MAX_BLOCK_SIZE);
            EXPECT_GT(get_max_compressed_size(Codec::Lz4, MAX_BLOCK_SIZE).value(), MAX_BLOCK_SIZE);
            for (const Codec codec : {Codec::None, Codec::Lz4}) {
                EXPECT_EQ(get_max_compressed_size(codec, MAX_BLOCK_SIZE + 1).status(), StatusCode::InvalidArgument);
                EXPECT_EQ(get_max_compressed_size(codec, ~usize{0}).status(), StatusCode::InvalidArgument);
            }

            const Bytes source(MAX_BLOCK_SIZE + 1);
            Bytes       workspace(get_workspace_size(Codec::Lz4));
            Bytes       packed(MAX_BLOCK_SIZE / 128);
            EXPECT_EQ(compress(Codec::Lz4, source, packed, workspace).status(), StatusCode::InvalidArgument);
            const Result<usize> size =
                compress(Codec::Lz4, Span<const byte>(source).first(MAX_BLOCK_SIZE), packed, workspace);
            ASSERT_TRUE(size.is_ok());

            Bytes      restored(MAX_BLOCK_SIZE + 1, byte{1});
            const auto block = Span<const byte>(packed).first(size.value());
            EXPECT_EQ(decompress(Codec::Lz4, block, restored), StatusCode::CorruptData);
            EXPECT_EQ(decompress(Codec::None, source, restored), StatusCode::CorruptData);
            restored.pop_back();
            EXPECT_EQ(decompress(Codec::Lz4, block, restored), StatusCode::Ok);
            EXPECT_TRUE(std::equal(restored.begin(), restored.end(), source.begin()));
        }

    } // namespace
} // namespace wmoge::compression::test
