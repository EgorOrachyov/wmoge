// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "test_images.hpp"

#include <wmoge/texture_tools/texture_compiler.hpp>

#include <cmp_core.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>

namespace wmoge::texture_tools::test {
    namespace {

        using render::TextureFormat;
        using render::TextureUse;

        [[nodiscard]] Image read(Span<const u8> file, StringView extension = "png") {
            Image       image;
            std::string error;
            EXPECT_TRUE(read_image(std::as_bytes(file), extension, image, error)) << error;
            return image;
        }

        [[nodiscard]] Image make_image(u32 width, u32 height, const Vec4& color) {
            return {.width = width, .height = height, .pixels = std::vector<Vec4>(usize{width} * height, color)};
        }

        [[nodiscard]] CompiledTexture compile(const Image& image, const TextureImport& settings) {
            CompiledTexture texture;
            std::string     error;
            EXPECT_TRUE(compile_texture(image, settings, texture, error)) << error;
            return texture;
        }

        void expect_near(const Vec4& a, const Vec4& b, f32 tolerance = 1e-4f) {
            EXPECT_NEAR(a.x, b.x, tolerance);
            EXPECT_NEAR(a.y, b.y, tolerance);
            EXPECT_NEAR(a.z, b.z, tolerance);
            EXPECT_NEAR(a.w, b.w, tolerance);
        }

        TEST(ImageTest, ReadsPngWithAllFilters) {
            const Image image = read(GRADIENT_PNG);
            ASSERT_EQ(image.width, 24u);
            ASSERT_EQ(image.height, 20u);
            EXPECT_TRUE(image.has_alpha);
            for (u32 y = 0; y < image.height; ++y) {
                for (u32 x = 0; x < image.width; ++x) {
                    const Vec4 expected(
                        static_cast<f32>(x * 10),
                        static_cast<f32>(y * 12),
                        static_cast<f32>(x * y % 256),
                        static_cast<f32>(255 - x % 7 * 20)
                    );
                    expect_near(image.at(x, y) * 255.0f, expected, 1e-2f);
                }
            }
        }

        TEST(ImageTest, ReadsPngWithPalette) {
            const Image image = read(PALETTE_PNG);
            ASSERT_EQ(image.width, 4u);
            expect_near(image.at(0, 0), {1.0f, 0.0f, 0.0f, 1.0f});
            expect_near(image.at(1, 1), {0.0f, 1.0f, 0.0f, 1.0f});
            expect_near(image.at(2, 1), {0.0f, 0.0f, 1.0f, 128.0f / 255.0f});
        }

        TEST(ImageTest, ReadsInterlacedPng) {
            const Image image = read(INTERLACED_PNG);
            ASSERT_EQ(image.width, 9u);
            ASSERT_EQ(image.height, 7u);
            EXPECT_FALSE(image.has_alpha);
            for (u32 y = 0; y < image.height; ++y) {
                for (u32 x = 0; x < image.width; ++x) {
                    const Vec4
                        expected(static_cast<f32>(x * 20), static_cast<f32>(y * 30), static_cast<f32>(x * y), 255);
                    expect_near(image.at(x, y) * 255.0f, expected, 1e-2f);
                }
            }
        }

        TEST(ImageTest, KeepsAllBitsOfDeepPng) {
            const Image image = read(DEEP_PNG);
            ASSERT_EQ(image.width, 3u);
            EXPECT_TRUE(image.has_alpha);
            for (u32 y = 0; y < image.height; ++y) {
                for (u32 x = 0; x < image.width; ++x) {
                    const f32 gray = static_cast<f32>(x * 1000 + y * 7);
                    expect_near(image.at(x, y) * 65535.0f, {gray, gray, gray, static_cast<f32>(65535 - x * 3)}, 1e-2f);
                }
            }
        }

        TEST(ImageTest, ReadsJpeg) {
            const Image image = read(GRADIENT_JPG, "jpg");
            ASSERT_EQ(image.width, 24u);
            ASSERT_EQ(image.height, 16u);
            EXPECT_FALSE(image.has_alpha);
            for (u32 y = 0; y < image.height; ++y) {
                for (u32 x = 0; x < image.width; ++x) {
                    const Vec4 expected(static_cast<f32>(x * 10), static_cast<f32>(y * 15), 100.0f, 255.0f);
                    expect_near(image.at(x, y) * 255.0f, expected, 20.0f);
                }
            }

            Image       damaged;
            std::string error;
            for (usize i = 0; i < sizeof(GRADIENT_JPG); ++i) {
                const Span<const u8> start = Span<const u8>(GRADIENT_JPG).first(i);
                EXPECT_FALSE(read_image(std::as_bytes(start), "jpg", damaged, error)) << i;
                EXPECT_FALSE(error.empty());
            }
        }

        TEST(ImageTest, RejectsLargeImages) {
            // A header without runs, whose width is one pixel too much.
            std::vector<u8> tga = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01, 0x40, 1, 0, 24, 0};
            tga.resize(tga.size() + 16385 * 3);
            const std::string hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 16385\n" + std::string(65540, '\1');
            Image             image;
            std::string       error;
            EXPECT_FALSE(read_image(std::as_bytes(Span<const u8>(tga)), "tga", image, error));
            EXPECT_FALSE(error.empty());
            error.clear();
            EXPECT_FALSE(read_image(std::as_bytes(Span<const char>(hdr.data(), hdr.size())), "hdr", image, error));
            EXPECT_FALSE(error.empty());
        }

        TEST(ImageTest, RejectsEveryDamagedPng) {
            // Checksums protect all bytes except the signature, whose damage makes it another format.
            std::vector<u8> file(std::begin(GRADIENT_PNG), std::end(GRADIENT_PNG));
            Image           image;
            std::string     error;
            for (usize i = 0; i < file.size(); ++i) {
                file[i] ^= 0x10;
                EXPECT_FALSE(read_image(std::as_bytes(Span<const u8>(file)), "png", image, error)) << i;
                EXPECT_FALSE(error.empty());
                file[i] ^= 0x10;
                EXPECT_FALSE(read_image(std::as_bytes(Span<const u8>(file).first(i)), "png", image, error)) << i;
            }
        }

        TEST(ImageTest, ReadsTgaWithRuns) {
            // Two pixels of blue, then one of green and one of red, from the bottom row to the top.
            const u8    file[] = {0, 0,  10, 0,    0,   0, 0, 0,    0, 0,   0, 0, 2, 0,  2,
                                  0, 24, 0,  0x81, 255, 0, 0, 0x01, 0, 255, 0, 0, 0, 255};
            const Image image  = read(file, "tga");
            ASSERT_EQ(image.width, 2u);
            expect_near(image.at(0, 1), {0.0f, 0.0f, 1.0f, 1.0f});
            expect_near(image.at(0, 0), {0.0f, 1.0f, 0.0f, 1.0f});
            expect_near(image.at(1, 0), {1.0f, 0.0f, 0.0f, 1.0f});

            Image       damaged;
            std::string error;
            for (usize i = 0; i < sizeof(file); ++i) {
                EXPECT_FALSE(read_image(std::as_bytes(Span<const u8>(file).first(i)), "tga", damaged, error)) << i;
            }
        }

        TEST(ImageTest, ReadsTgaFromTheRight) {
            const u8    file[] = {0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 8, 16, 255, 0};
            const Image image  = read(file, "tga");
            expect_near(image.at(0, 0), {0.0f, 0.0f, 0.0f, 1.0f});
            expect_near(image.at(1, 0), {1.0f, 1.0f, 1.0f, 1.0f});
        }

        TEST(ImageTest, ReadsHdr) {
            std::string file = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
            for (const int value : {128, 64, 32, 131, 0, 0, 0, 0}) {
                file += static_cast<char>(value);
            }

            const Image image = read({reinterpret_cast<const u8*>(file.data()), file.size()}, "hdr");
            EXPECT_TRUE(image.is_linear);
            expect_near(image.at(0, 0), {4.0f, 2.0f, 1.0f, 1.0f});
            expect_near(image.at(1, 0), {0.0f, 0.0f, 0.0f, 1.0f});

            Image       damaged;
            std::string error;
            for (usize i = 0; i < file.size(); ++i) {
                const Span<const char> start(file.data(), i);
                EXPECT_FALSE(read_image(std::as_bytes(start), "hdr", damaged, error)) << i;
            }
        }

        TEST(ImageTest, ShrinksOddSizesWithoutShift) {
            Image image      = make_image(3, 1, {});
            image.at(0, 0).x = 3.0f;
            expect_near(shrink(image, 1, 1).at(0, 0), {1.0f, 0.0f, 0.0f, 0.0f});

            image.at(2, 0).x   = 3.0f;
            const Image result = shrink(image, 2, 1);
            EXPECT_NEAR(result.at(0, 0).x, 2.0f, 1e-5f);
            EXPECT_NEAR(result.at(1, 0).x, 2.0f, 1e-5f);
        }

        TEST(TextureCompilerTest, SplitsMipsIntoParts) {
            const CompiledTexture texture =
                compile(make_image(256, 128, {0.2f, 0.4f, 0.6f, 1.0f}), {.quality = 0.0f, .use = TextureUse::Mask});
            EXPECT_EQ(texture.desc.format, TextureFormat::Bc7);
            EXPECT_EQ(texture.desc.mips, 9u);
            EXPECT_EQ(texture.desc.base_mip, 2u);
            ASSERT_EQ(texture.parts.size(), 3u);
            EXPECT_EQ(texture.parts[0].size(), render::get_mips_size(texture.desc, 2, 9));
            EXPECT_EQ(texture.parts[1].size(), 32u * 16u * 16u);
            EXPECT_EQ(texture.parts[2].size(), 64u * 32u * 16u);
            EXPECT_TRUE(render::is_valid_texture(texture.desc));
        }

        TEST(TextureCompilerTest, KeepsLargeMipsInWholeBlocks) {
            // 1000x600 and 500x300 consist of whole blocks, 250x150 does not.
            const TextureImport   settings{.use = TextureUse::Normal};
            const CompiledTexture texture = compile(make_image(1001, 602, {0.5f, 0.5f, 1.0f, 1.0f}), settings);
            EXPECT_EQ(texture.desc.width, 1000u);
            EXPECT_EQ(texture.desc.height, 600u);
            EXPECT_EQ(texture.desc.base_mip, 1u);
        }

        TEST(TextureCompilerTest, AveragesLightInsteadOfNumbers) {
            Image image                   = make_image(2, 1, {0.0f, 0.0f, 0.0f, 1.0f});
            image.at(1, 0)                = {1.0f, 1.0f, 1.0f, 1.0f};
            const CompiledTexture texture = compile(image, {.uncompressed = true});
            ASSERT_EQ(texture.desc.format, TextureFormat::Rgba8Srgb);
            EXPECT_EQ(std::to_integer<u32>(texture.parts[0][16]), 188u);

            const CompiledTexture mask = compile(image, {.use = TextureUse::Mask, .uncompressed = true});
            EXPECT_EQ(std::to_integer<u32>(mask.parts[0][16]), 128u);
        }

        TEST(TextureCompilerTest, IgnoresTheColorOfTransparentPixels) {
            Image image                   = make_image(2, 1, {1.0f, 0.0f, 0.0f, 1.0f});
            image.at(1, 0)                = {0.0f, 1.0f, 0.0f, 0.0f};
            const CompiledTexture texture = compile(image, {.uncompressed = true});
            EXPECT_GE(std::to_integer<u32>(texture.parts[0][16]), 250u);
            EXPECT_LE(std::to_integer<u32>(texture.parts[0][17]), 20u);
            EXPECT_EQ(std::to_integer<u32>(texture.parts[0][19]), 128u);
        }

        TEST(TextureCompilerTest, CompressesCloseToTheSource) {
            const Image           image   = read(GRADIENT_PNG);
            const CompiledTexture texture = compile(image, {.quality = 0.2f, .use = TextureUse::Mask, .mips = false});
            ASSERT_EQ(texture.parts.size(), 1u);
            f64 error = 0.0;
            for (u32 block = 0; block < 6 * 5; ++block) {
                unsigned char pixels[64];
                DecompressBlockBC7(
                    reinterpret_cast<const unsigned char*>(texture.parts[0].data()) + block * 16,
                    pixels,
                    nullptr
                );
                for (u32 i = 0; i < 16; ++i) {
                    const Vec4& source   = image.at(block % 6 * 4 + i % 4, block / 6 * 4 + i / 4);
                    const f32   values[] = {source.x, source.y, source.z, source.w};
                    for (u32 channel = 0; channel < 4; ++channel) {
                        const f64 difference = static_cast<f64>(values[channel]) * 255.0 - pixels[i * 4 + channel];
                        error += difference * difference;
                    }
                }
            }

            EXPECT_LT(std::sqrt(error / (24.0 * 20.0 * 4.0)), 8.0);
        }

        TEST(TextureCompilerTest, StoresBrightLight) {
            Image image                   = make_image(4, 4, {20.0f, 5.0f, 0.25f, 1.0f});
            image.is_linear               = true;
            const CompiledTexture texture = compile(image, {.use = TextureUse::Hdr, .mips = false});
            ASSERT_EQ(texture.desc.format, TextureFormat::Bc6h);

            unsigned short pixels[48];
            DecompressBlockBC6(reinterpret_cast<const unsigned char*>(texture.parts[0].data()), pixels, nullptr);
            EXPECT_NEAR(pixels[0], 0x4D00, 64); // 20 as a half float.
            EXPECT_NEAR(pixels[1], 0x4500, 64);
            EXPECT_NEAR(pixels[2], 0x3400, 64);

            CompiledTexture result;
            std::string     error;
            EXPECT_FALSE(compile_texture(image, {}, result, error));
            EXPECT_NE(error.find("Hdr"), std::string::npos);
        }

        TEST(TextureCompilerTest, CompressesCubemapsOfLight) {
            std::vector<Image> images;
            for (const u32 size : {8u, 4u}) {
                for (u32 face = 0; face < 6; ++face) {
                    Image& image = images.emplace_back(make_image(size, size, {static_cast<f32>(1u << face), 1, 1, 1}));
                    image.is_linear = true;
                }
            }

            CompiledTexture texture;
            std::string     error;
            ASSERT_TRUE(compile_light_cubemap(images, 0.1f, texture, error)) << error;
            EXPECT_TRUE(texture.desc.cube);
            EXPECT_EQ(texture.desc.layers, 6u);
            EXPECT_EQ(texture.desc.mips, 2u);
            EXPECT_EQ(texture.desc.base_mip, 0u);
            ASSERT_EQ(texture.parts.size(), 1u);
            ASSERT_EQ(texture.parts[0].size(), (6u * 4u + 6u) * 16u);
            for (u32 block = 0; block < 30; ++block) {
                unsigned short pixels[48];
                const auto*    data = reinterpret_cast<const unsigned char*>(texture.parts[0].data()) + block * 16;
                DecompressBlockBC6(data, pixels, nullptr);
                const u32 face = block < 24 ? block / 4 : block - 24;
                EXPECT_NEAR(pixels[0], 0x3C00 + static_cast<int>(face) * 0x400, 64); // Powers of two as half floats.
            }

            images.pop_back();
            EXPECT_FALSE(compile_light_cubemap(images, 0.1f, texture, error));
        }

        TEST(TextureCompilerTest, FlipsTheGreenOfNormalMaps) {
            const Image         image    = make_image(1, 1, {0.5f, 0.75f, 0.9f, 1.0f});
            const TextureImport settings = {.use = TextureUse::Normal, .uncompressed = true, .flip_green = true};
            EXPECT_EQ(std::to_integer<u32>(compile(image, settings).parts[0][1]), 64u);
        }

        TEST(TextureCompilerTest, GivesEqualResults) {
            const Image image = read(GRADIENT_PNG);
            EXPECT_EQ(compile(image, {}).parts, compile(image, {}).parts);
        }

        TEST(TextureCompilerTest, MeasuresSpeed) {
            Image image = make_image(128, 128, {});
            for (u32 i = 0; i < image.pixels.size(); ++i) {
                const f32 x     = static_cast<f32>(i % 128) / 128.0f;
                const f32 y     = static_cast<f32>(i / 128) / 128.0f;
                image.pixels[i] = {0.5f + 0.5f * std::sin(x * 40.0f), y, 0.5f + 0.5f * std::cos(x * y * 90.0f), 1.0f};
            }

            for (const f32 quality : {0.1f, 0.5f}) {
                const auto begin = std::chrono::steady_clock::now();
                static_cast<void>(compile(image, {.quality = quality, .mips = false}));
                const std::chrono::duration<f64, std::milli> time = std::chrono::steady_clock::now() - begin;
                std::printf(
                    "MEASURE BC7 quality %.2f: %.1f ms for 16384 pixels\n",
                    static_cast<f64>(quality),
                    time.count()
                );
            }
        }

    } // namespace
} // namespace wmoge::texture_tools::test
