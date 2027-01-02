// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/shader/shader_library.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <vector>

namespace wmoge::shader::test {
    namespace {

        constexpr u64        HASH = 42;
        constexpr PassId     PASS{.shader = "tone", .pass = "main", .interface_hash = HASH};
        constexpr StringView TEXT = "tonemainvspstwo";

        class SilentSink final : public LogSink {
        public:
            void write(const LogMessage&) noexcept override {}
        };

        /** @brief A library with one pass of two variants, of which the second is excluded, and two states. */
        class ShaderLibraryTest : public ::testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                m_code[0] = 0x0723'0203;

                m_header.shaders   = add(&m_shader, 1);
                m_header.passes    = add(&m_pass, 1);
                m_header.variants  = add(m_variants, 2);
                m_header.stages    = add(m_stages, 2);
                m_header.states    = add(m_states, 2);
                m_header.targets   = add(m_targets, 3);
                m_header.bindings  = add(&m_binding, 1);
                m_header.text      = add(TEXT.data(), static_cast<u32>(TEXT.size()));
                m_header.code      = add(reinterpret_cast<const byte*>(m_code), sizeof(m_code));
                m_header.file_size = static_cast<u32>(m_words.size() * sizeof(u64));
                seal();
            }

            void TearDown() override { log::shutdown(); }

            template<typename T>
            format::Section add(const T* records, u32 count) {
                const usize offset = m_words.size();
                m_words.resize(offset + (count * sizeof(T) + 7) / 8);
                std::memcpy(m_words.data() + offset, records, count * sizeof(T));
                return {static_cast<u32>(offset * sizeof(u64)), count};
            }

            template<typename T>
            T& get(format::Section section, usize index = 0) {
                return reinterpret_cast<T*>(get_bytes().data() + section.offset)[index];
            }

            Span<byte> get_bytes() { return std::as_writable_bytes(Span<u64>(m_words)); }

            /** @brief Store the header with a matching checksum, so that later checks are reached. */
            void seal() {
                std::memcpy(m_words.data(), &m_header, sizeof(m_header));
                constexpr usize START = offsetof(format::Header, checksum) + sizeof(u64);
                m_header.checksum     = compute_checksum(get_bytes().subspan(START));
                std::memcpy(m_words.data(), &m_header, sizeof(m_header));
            }

            StatusCode open() { return ShaderLibrary::open(get_bytes()).status().get_code(); }

            SystemAllocator  m_allocator;
            SilentSink       m_sink;
            std::vector<u64> m_words = std::vector<u64>(sizeof(format::Header) / sizeof(u64));
            format::Header   m_header;

            format::Shader m_shader{
                .interface_hash     = HASH,
                .name               = {0, 4},
                .passes             = {0, 1},
                .bindings           = {0, 1},
                .root_constant_size = 8,
            };
            format::Pass    m_pass{.name = {4, 4}, .variants = {0, 2}, .states = {0, 2}, .shader = 0};
            format::Variant m_variants[2] = {{.pass = 0, .stages = {0, 2}}, {.pass = 0, .stages = {2, 0}}};
            format::Stage   m_stages[2]   = {
                {.stage = rhi::ShaderStage::Vertex, .entry_point = {8, 2}, .code = {0, 24}},
                {.stage = rhi::ShaderStage::Pixel, .entry_point = {10, 2}, .code = {0, 24}},
            };
            format::State m_states[2] = {
                {.name = {}, .targets = {0, 1}, .cull_mode = rhi::CullMode::None},
                {.name = {12, 3}, .targets = {1, 2}},
            };
            format::ColorTarget m_targets[3] = {{.write_mask = 15}, {.write_mask = 1}, {.write_mask = 2}};
            rhi::ShaderBinding  m_binding{.set = 1, .slot = 0, .type = rhi::BindingType::Buffer};
            u32                 m_code[6] = {};
        };

        TEST_F(ShaderLibraryTest, FindsPassesAndVariants) {
            const auto library = ShaderLibrary::open(get_bytes());
            ASSERT_TRUE(library.is_ok());
            const auto pass = library.value().find_pass(PASS);
            ASSERT_TRUE(pass.is_ok());
            EXPECT_EQ(library.value().get_name(*pass.value()), "main");
            EXPECT_NE(library.value().find_variant(*pass.value(), 0), nullptr);
            EXPECT_EQ(library.value().find_variant(*pass.value(), 1), nullptr);
            EXPECT_EQ(library.value().find_variant(*pass.value(), 2), nullptr);

            PassId id = PASS;
            id.pass   = "other";
            EXPECT_EQ(library.value().find_pass(id).status(), StatusCode::NotFound);
            id        = PASS;
            id.shader = "other";
            EXPECT_EQ(library.value().find_pass(id).status(), StatusCode::NotFound);
            id                = PASS;
            id.interface_hash = HASH + 1;
            EXPECT_EQ(library.value().find_pass(id).status(), StatusCode::VersionMismatch);
        }

        TEST_F(ShaderLibraryTest, DescribesShadersAndPipelines) {
            const auto library = ShaderLibrary::open(get_bytes());
            ASSERT_TRUE(library.is_ok());
            const auto* const variant = library.value().find_variant(*library.value().find_pass(PASS).value());
            ASSERT_NE(variant, nullptr);
            EXPECT_FALSE(library.value().has_stage(*variant, rhi::ShaderStage::Compute));

            const rhi::ShaderDesc desc = library.value().get_shader_desc(*variant, rhi::ShaderStage::Pixel);
            EXPECT_EQ(desc.entry_point, "ps");
            EXPECT_EQ(desc.code.size(), sizeof(m_code));
            EXPECT_EQ(desc.layout.root_constant_size, 8);
            ASSERT_EQ(desc.layout.bindings.size(), 1);
            EXPECT_EQ(desc.layout.bindings[0].type, rhi::BindingType::Buffer);

            const rhi::Format    formats[] = {rhi::Format::Rgba8Unorm, rhi::Format::Rgba16Float};
            rhi::ColorTargetDesc targets[2];
            GraphicsPipelineInfo info{.variant = variant, .color_formats = formats};
            const auto           shared = library.value().make_pipeline_desc(info, targets);
            ASSERT_TRUE(shared.is_ok());
            EXPECT_EQ(shared.value().cull_mode, rhi::CullMode::None);
            EXPECT_EQ(targets[1].format, rhi::Format::Rgba16Float);
            EXPECT_EQ(targets[1].write_mask.bits(), 15);

            info.state = "two";
            ASSERT_TRUE(library.value().make_pipeline_desc(info, targets).is_ok());
            EXPECT_EQ(targets[1].write_mask.bits(), 2);
            info.color_formats = {formats, 1};
            EXPECT_EQ(library.value().make_pipeline_desc(info, targets).status(), StatusCode::InvalidArgument);
            info.state = "other";
            EXPECT_EQ(library.value().make_pipeline_desc(info, targets).status(), StatusCode::NotFound);
        }

        TEST_F(ShaderLibraryTest, RejectsEveryDamagedByte) {
            const Span<byte> bytes = get_bytes();
            for (usize i = 0; i < bytes.size(); ++i) {
                bytes[i] ^= byte{0x40};
                const StatusCode code = open();
                EXPECT_TRUE(code == StatusCode::CorruptData || code == StatusCode::VersionMismatch) << i;
                bytes[i] ^= byte{0x40};
            }

            for (usize size = 0; size < bytes.size(); size += 4) {
                EXPECT_EQ(ShaderLibrary::open(bytes.first(size)).status(), StatusCode::CorruptData) << size;
            }

            EXPECT_EQ(ShaderLibrary::open(bytes.subspan(4)).status(), StatusCode::InvalidArgument);
            EXPECT_EQ(open(), StatusCode::Ok);
        }

        TEST_F(ShaderLibraryTest, RejectsUnknownVersions) {
            ++m_header.version;
            seal();
            EXPECT_EQ(open(), StatusCode::VersionMismatch);
        }

        TEST_F(ShaderLibraryTest, RejectsInvalidRecordsWithValidChecksum) {
            const auto expect_corrupt = [&](auto& field, auto value) {
                const auto original = field;
                field               = value;
                seal();
                EXPECT_EQ(open(), StatusCode::CorruptData);
                field = original;
                seal();
                EXPECT_EQ(open(), StatusCode::Ok);
            };
            constexpr u32 HUGE_COUNT = 0xFFFF'FFFF;
            expect_corrupt(m_header.stages.count, HUGE_COUNT);
            expect_corrupt(m_header.code.offset, 4u);
            expect_corrupt(get<format::Shader>(m_header.shaders).name.first, HUGE_COUNT);
            expect_corrupt(get<format::Shader>(m_header.shaders).root_constant_size, 132u);
            expect_corrupt(get<format::Pass>(m_header.passes).shader, 1u);
            expect_corrupt(get<format::Pass>(m_header.passes).variants.count, 3u);
            expect_corrupt(get<format::Variant>(m_header.variants, 1).pass, 1u);
            expect_corrupt(get<format::Stage>(m_header.stages).code.first, 2u);
            expect_corrupt(get<format::Stage>(m_header.stages).code.count, 28u);
            expect_corrupt(get<format::Stage>(m_header.stages).stage, rhi::ShaderStage{0x80});
            expect_corrupt(get<format::State>(m_header.states).targets.count, 0u);
            expect_corrupt(get<format::State>(m_header.states).cull_mode, rhi::CullMode{200});
            expect_corrupt(get<format::ColorTarget>(m_header.targets).write_mask, u8{16});
            expect_corrupt(get<rhi::ShaderBinding>(m_header.bindings).set, decltype(rhi::ShaderBinding::set){0});
        }

    } // namespace
} // namespace wmoge::shader::test
