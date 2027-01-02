// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/checksum.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization/byte_reader.hpp>
#include <wmoge/serialization/byte_writer.hpp>
#include <wmoge/serialization/cooked_file.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace wmoge::serialization {

    namespace {

        /** @brief Block of an unknown type, which is enough for the file around it. */
        struct TestBlock {
            schema::BlockHeader header{StringId::from_string("test.Block"), 7, sizeof(TestBlock), 4, 0, 0};
            u32                 values[4] = {1, 2, 3, 4};

            [[nodiscard]] Span<const byte> bytes() const { return std::as_bytes(Span<const TestBlock>(this, 1)); }
        };

        constexpr usize FILE_SIZE = 32 + sizeof(TestBlock);

        class CookedFileTest : public testing::Test {
        protected:
            void SetUp() override { ASSERT_TRUE(write_cooked_file(m_block.bytes(), m_file)); }

            [[nodiscard]] StatusCode open(usize size = FILE_SIZE) {
                return open_cooked_file(Span<byte>(m_file).first(size)).status().get_code();
            }

        protected:
            TestBlock m_block;
            alignas(COOKED_FILE_ALIGNMENT) std::array<byte, FILE_SIZE + 1> m_file{};
        };

        TEST(ByteStreamTest, RoundTripsAllTypesAtUnalignedPositions) {
            std::array<byte, 128> memory;
            memory.fill(byte{0xff});
            const Uuid id{{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}};
            const byte raw[] = {byte{5}, byte{6}, byte{7}};

            ByteWriter writer(memory);
            writer.write_u8(200);
            writer.write_u16(0x1234);
            writer.write_u32(0xdeadbeef);
            writer.write_u64(std::numeric_limits<u64>::max() - 1);
            writer.write_i8(-5);
            writer.write_i16(-300);
            writer.write_i32(-70000);
            writer.write_i64(std::numeric_limits<i64>::min());
            writer.write_f32(-0.1f);
            writer.write_f64(1e300);
            writer.write_string_id(StringId::from_string("name"));
            writer.write_uuid(id);
            writer.write_bytes(raw);
            writer.align(16);
            ASSERT_TRUE(writer.status());
            EXPECT_EQ(writer.position() % 16, 0u);
            EXPECT_EQ(memory[1], byte{0x34});
            EXPECT_EQ(writer.written().back(), byte{0});

            ByteReader reader(writer.written());
            EXPECT_EQ(reader.read_u8(), 200);
            EXPECT_EQ(reader.read_u16(), 0x1234);
            EXPECT_EQ(reader.read_u32(), 0xdeadbeefu);
            EXPECT_EQ(reader.read_u64(), std::numeric_limits<u64>::max() - 1);
            EXPECT_EQ(reader.read_i8(), -5);
            EXPECT_EQ(reader.read_i16(), -300);
            EXPECT_EQ(reader.read_i32(), -70000);
            EXPECT_EQ(reader.read_i64(), std::numeric_limits<i64>::min());
            EXPECT_EQ(reader.read_f32(), -0.1f);
            EXPECT_EQ(reader.read_f64(), 1e300);
            EXPECT_EQ(reader.read_string_id(), StringId::from_string("name"));
            EXPECT_EQ(reader.read_uuid(), id);
            EXPECT_TRUE(std::ranges::equal(reader.read_bytes(3), raw));
            reader.align(16);
            EXPECT_TRUE(reader.status());
            EXPECT_EQ(reader.remaining(), 0u);
        }

        TEST(ByteStreamTest, FirstReadErrorStays) {
            const byte memory[] = {byte{1}, byte{2}, byte{3}};
            ByteReader reader(memory);
            EXPECT_EQ(reader.read_u8(), 1);
            EXPECT_EQ(reader.read_u32(), 0u);
            EXPECT_EQ(reader.status().get_code(), StatusCode::EndOfData);
            EXPECT_EQ(reader.position(), 1u);
            EXPECT_EQ(reader.read_u8(), 0);
            EXPECT_TRUE(reader.read_bytes(1).empty());
            EXPECT_EQ(reader.read_uuid(), Uuid{});

            ByteReader sized(memory);
            EXPECT_TRUE(sized.read_bytes(std::numeric_limits<usize>::max()).empty());
            EXPECT_EQ(sized.status().get_code(), StatusCode::EndOfData);

            ByteReader aligned(memory);
            static_cast<void>(aligned.read_u8());
            aligned.align(8);
            EXPECT_EQ(aligned.status().get_code(), StatusCode::EndOfData);

            ByteReader empty({});
            EXPECT_TRUE(empty.read_bytes(0).empty());
            empty.align(8);
            EXPECT_TRUE(empty.status());
        }

        TEST(ByteStreamTest, FirstWriteErrorStaysAndKeepsMemory) {
            byte       memory[] = {byte{9}, byte{9}, byte{9}};
            ByteWriter writer(memory);
            writer.write_u8(1);
            writer.write_u32(2);
            writer.write_u8(3);
            EXPECT_EQ(writer.status().get_code(), StatusCode::OutOfCapacity);
            EXPECT_EQ(writer.written().size(), 1u);
            EXPECT_EQ(memory[1], byte{9});

            ByteWriter aligned(memory);
            aligned.write_u8(1);
            aligned.align(8);
            EXPECT_EQ(aligned.status().get_code(), StatusCode::OutOfCapacity);
            EXPECT_EQ(memory[1], byte{9});
        }

        TEST_F(CookedFileTest, ReturnsTheBlockInPlace) {
            EXPECT_EQ(get_cooked_file_size(m_block.bytes()), FILE_SIZE);
            const auto block = open_cooked_file(Span<byte>(m_file).first(FILE_SIZE));
            ASSERT_TRUE(block);
            EXPECT_EQ(block.value().data(), m_file.data() + 32);
            EXPECT_TRUE(std::ranges::equal(block.value(), m_block.bytes()));
        }

        TEST_F(CookedFileTest, PlacesBlocksAtTheirAlignment) {
            m_block.header.alignment = 64;
            EXPECT_EQ(get_cooked_file_size(m_block.bytes()), 64 + sizeof(TestBlock));
            alignas(COOKED_FILE_ALIGNMENT) std::array<byte, 64 + sizeof(TestBlock)> file;
            file.fill(byte{0xff});
            ASSERT_TRUE(write_cooked_file(m_block.bytes(), file));
            EXPECT_EQ(file[40], byte{0});
            const auto block = open_cooked_file(file);
            ASSERT_TRUE(block);
            EXPECT_EQ(block.value().data(), file.data() + 64);
        }

        TEST_F(CookedFileTest, RejectsInvalidBlocksAndSmallDestinations) {
            EXPECT_EQ(
                write_cooked_file(m_block.bytes(), Span<byte>(m_file).first(FILE_SIZE - 1)).get_code(),
                StatusCode::OutOfCapacity
            );
            EXPECT_EQ(get_cooked_file_size(m_block.bytes().first(8)), 0u);
            EXPECT_EQ(write_cooked_file(m_block.bytes().first(8), m_file).get_code(), StatusCode::InvalidArgument);
            EXPECT_EQ(write_cooked_file({}, m_file).get_code(), StatusCode::InvalidArgument);
            m_block.header.alignment = 128;
            EXPECT_EQ(write_cooked_file(m_block.bytes(), m_file).get_code(), StatusCode::InvalidArgument);
        }

        TEST_F(CookedFileTest, DetectsEveryDamagedByte) {
            for (usize i = 0; i < FILE_SIZE; ++i) {
                m_file[i] ^= byte{1};
                const StatusCode expected = i >= 4 && i < 8 ? StatusCode::VersionMismatch : StatusCode::CorruptData;
                EXPECT_EQ(open(), expected) << i;
                m_file[i] ^= byte{1};
            }

            EXPECT_EQ(open(), StatusCode::Ok);
        }

        TEST_F(CookedFileTest, DetectsWrongSizes) {
            for (usize size = 0; size < FILE_SIZE; ++size) {
                EXPECT_EQ(open(size), StatusCode::CorruptData) << size;
            }

            EXPECT_EQ(open(FILE_SIZE + 1), StatusCode::CorruptData);
        }

        TEST_F(CookedFileTest, RequiresAlignedMemory) {
            EXPECT_EQ(open_cooked_file(Span<byte>(m_file).subspan(8)).status().get_code(), StatusCode::InvalidArgument);
        }

    } // namespace

} // namespace wmoge::serialization
