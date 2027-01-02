// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/color.hpp>
#include <wmoge/texture_tools/texture_compiler.hpp>

#include <cmp_core.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace wmoge::texture_tools {

    namespace {

        using render::TextureFormat;
        using render::TextureUse;

        constexpr u32 BLOCK_SIZE = 4;  ///< Pixels along one side of a compressed block.
        constexpr u32 BASE_SIZE  = 64; ///< Mips up to this size are always loaded.
        constexpr f32 MAX_HALF   = 65504.0f;

        [[nodiscard]] f32 to_linear(f32 value) {
            return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
        }

        [[nodiscard]] f32 to_srgb(f32 value) {
            return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
        }

        [[nodiscard]] u8 to_u8(f32 value) {
            return static_cast<u8>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
        }

        /** @brief Convert a value that is neither negative nor too large. */
        [[nodiscard]] u16 to_half(f32 value) {
            const u32 bits     = std::bit_cast<u32>(std::clamp(value, 0.0f, MAX_HALF));
            const i32 exponent = static_cast<i32>(bits >> 23) - 127 + 15;
            if (exponent <= 0) {
                return static_cast<u16>(std::lround(std::clamp(value, 0.0f, MAX_HALF) * 16777216.0f));
            }

            return static_cast<u16>(
                std::min<u32>((static_cast<u32>(exponent) << 10) + (((bits & 0x7F'FFFF) + 0x1000) >> 13), 0x7BFF)
            );
        }

        /** @brief Prepare the values so that their average is meaningful. */
        void decode(Image& image, const TextureImport& settings) {
            for (Vec4& pixel : image.pixels) {
                switch (settings.use) {
                    case TextureUse::Color: {
                        if (!image.is_linear) {
                            pixel = {to_linear(pixel.x), to_linear(pixel.y), to_linear(pixel.z), pixel.w};
                        }

                        // Transparent pixels hardly count, or their color would show around the visible ones.
                        const f32 weight = pixel.w + 1.0f / 256.0f;
                        pixel            = {pixel.x * weight, pixel.y * weight, pixel.z * weight, pixel.w};
                        break;
                    }
                    case TextureUse::Normal: {
                        const f32 x = pixel.x * 2.0f - 1.0f;
                        const f32 y = (pixel.y * 2.0f - 1.0f) * (settings.flip_green ? -1.0f : 1.0f);
                        pixel       = {x, y, std::sqrt(std::max(1.0f - x * x - y * y, 0.0f)), 1.0f};
                        break;
                    }
                    case TextureUse::Mask:
                    case TextureUse::Hdr:
                        break;
                }
            }
        }

        [[nodiscard]] Vec4 encode(const Vec4& pixel, TextureUse use) {
            if (use == TextureUse::Color) {
                const f32 scale = 1.0f / (pixel.w + 1.0f / 256.0f);
                return {to_srgb(pixel.x * scale), to_srgb(pixel.y * scale), to_srgb(pixel.z * scale), pixel.w};
            }

            if (use == TextureUse::Normal) {
                const Vec3 normal = pixel.xyz();
                const f32  length = math::length(normal);
                const Vec3 unit   = length > 1e-6f ? normal * (1.0f / length) : Vec3(0.0f, 0.0f, 1.0f);
                return {unit.x * 0.5f + 0.5f, unit.y * 0.5f + 0.5f, unit.z * 0.5f + 0.5f, 1.0f};
            }

            return pixel;
        }

        [[nodiscard]] TextureFormat get_format(const TextureImport& settings) {
            switch (settings.use) {
                case TextureUse::Color:
                    return settings.uncompressed ? TextureFormat::Rgba8Srgb : TextureFormat::Bc7Srgb;
                case TextureUse::Normal:
                    return settings.uncompressed ? TextureFormat::Rgba8 : TextureFormat::Bc5;
                case TextureUse::Mask:
                    return settings.uncompressed ? TextureFormat::Rgba8 : TextureFormat::Bc7;
                case TextureUse::Hdr:
                    return settings.uncompressed ? TextureFormat::Rgba16Float : TextureFormat::Bc6h;
            }

            return TextureFormat::Rgba8;
        }

        /** @brief Settings of the compressors. Creating the first ones fills tables that all threads share. */
        class CompressorOptions {
        public:
            explicit CompressorOptions(f32 quality, bool has_alpha) {
                CreateOptionsBC6(&m_bc6);
                CreateOptionsBC7(&m_bc7);
                SetQualityBC6(m_bc6, quality);
                SetQualityBC7(m_bc7, quality);
                SetAlphaOptionsBC7(m_bc7, has_alpha, false, false);

                // The other kinds of blocks improve the result only a little, but take three to six times as long.
                if (quality < 0.5f) {
                    SetMaskBC7(m_bc7, has_alpha ? 0b0110'0000 : 0b0100'0010);
                } else {
                    SetMaskBC7(m_bc7, has_alpha ? 0b1111'1111 : 0b1100'1111);
                }
            }

            ~CompressorOptions() {
                DestroyOptionsBC6(m_bc6);
                DestroyOptionsBC7(m_bc7);
            }

            CompressorOptions(const CompressorOptions&)            = delete;
            CompressorOptions& operator=(const CompressorOptions&) = delete;

            [[nodiscard]] const void* get_bc6() const { return m_bc6; }
            [[nodiscard]] const void* get_bc7() const { return m_bc7; }

        private:
            void* m_bc6 = nullptr;
            void* m_bc7 = nullptr;
        };

        void fill_shared_tables() {
            static const CompressorOptions warm_up(0.0f, false); // Fills them exactly once.
        }

        void write_block(
            const Vec4 (&pixels)[16],
            TextureFormat            format,
            const CompressorOptions& options,
            unsigned char*           out
        ) {
            unsigned char bytes[4][16];
            for (u32 i = 0; i < 16; ++i) {
                const f32 values[] = {pixels[i].x, pixels[i].y, pixels[i].z, pixels[i].w};
                for (u32 channel = 0; channel < 4; ++channel) {
                    bytes[channel][i] = to_u8(values[channel]);
                }
            }

            if (format == TextureFormat::Bc5) {
                CompressBlockBC5(bytes[0], 4, bytes[1], 4, out, nullptr);
            } else if (format == TextureFormat::Bc6h) {
                unsigned short values[48];
                for (u32 i = 0; i < 16; ++i) {
                    values[i * 3]     = to_half(pixels[i].x);
                    values[i * 3 + 1] = to_half(pixels[i].y);
                    values[i * 3 + 2] = to_half(pixels[i].z);
                }

                CompressBlockBC6(values, 12, out, options.get_bc6());
            } else {
                unsigned char values[64];
                for (u32 i = 0; i < 64; ++i) {
                    values[i] = bytes[i % 4][i / 4];
                }

                CompressBlockBC7(values, 16, out, options.get_bc7());
            }
        }

        void write_mip(
            const Image&             image,
            TextureUse               use,
            TextureFormat            format,
            const CompressorOptions& options,
            byte*                    out
        ) {
            auto* const target = reinterpret_cast<unsigned char*>(out);
            if (!rhi::get_format_info(render::to_rhi_format(format)).is_compressed()) {
                for (usize i = 0; i < image.pixels.size(); ++i) {
                    const Vec4 pixel    = encode(image.pixels[i], use);
                    const f32  values[] = {pixel.x, pixel.y, pixel.z, pixel.w};
                    for (usize channel = 0; channel < 4; ++channel) {
                        if (format == TextureFormat::Rgba16Float) {
                            const u16 half = to_half(values[channel]);
                            std::memcpy(target + (i * 4 + channel) * sizeof(u16), &half, sizeof(u16));
                        } else {
                            target[i * 4 + channel] = to_u8(values[channel]);
                        }
                    }
                }

                return;
            }

            usize offset = 0;
            for (u32 y = 0; y < image.height; y += BLOCK_SIZE) {
                for (u32 x = 0; x < image.width; x += BLOCK_SIZE) {
                    Vec4 pixels[16];
                    for (u32 i = 0; i < 16; ++i) {
                        // Small mips repeat their last pixels.
                        const u32 column = std::min(x + i % BLOCK_SIZE, image.width - 1);
                        const u32 row    = std::min(y + i / BLOCK_SIZE, image.height - 1);
                        pixels[i]        = encode(image.at(column, row), use);
                    }

                    write_block(pixels, format, options, target + offset);
                    offset += 16;
                }
            }
        }

        /** @brief Return the size of an image that fits into the limit and consists of whole blocks. */
        [[nodiscard]] Vec2u get_target_size(const Image& image, const TextureImport& settings, bool is_compressed) {
            const u32 size = std::max(image.width, image.height);
            const f32 scale =
                size > settings.max_size ? static_cast<f32>(settings.max_size) / static_cast<f32>(size) : 1.0f;
            const auto fit = [&](u32 length) {
                const u32 result = std::max(static_cast<u32>(static_cast<f32>(length) * scale + 0.5f), 1u);
                return is_compressed && result > BLOCK_SIZE ? result / BLOCK_SIZE * BLOCK_SIZE : result;
            };
            return {fit(image.width), fit(image.height)};
        }

        /** @brief Return the largest mip of the base part. All larger mips consist of whole blocks. */
        [[nodiscard]] u32 get_base_mip(u32 width, u32 height, u32 mips, bool is_compressed) {
            u32 mip = 0;
            while (mip + 1 < mips && std::max(width >> mip, height >> mip) > BASE_SIZE) {
                const u32 next_width  = width >> (mip + 1);
                const u32 next_height = height >> (mip + 1);
                if (is_compressed && (next_width % BLOCK_SIZE != 0 || next_height % BLOCK_SIZE != 0)) {
                    break;
                }

                ++mip;
            }

            return mip;
        }

    } // namespace

    bool
    compile_texture(Image image, const TextureImport& settings, CompiledTexture& out_texture, std::string& out_error) {
        if (image.is_linear && settings.use != TextureUse::Hdr) {
            out_error = "an HDR image needs the use Hdr";
            return false;
        }

        const TextureFormat format        = get_format(settings);
        const bool          is_compressed = rhi::get_format_info(render::to_rhi_format(format)).is_compressed();
        decode(image, settings);
        const Vec2u size = get_target_size(image, settings, is_compressed);
        if (size.x != image.width || size.y != image.height) {
            image = shrink(image, size.x, size.y);
        }

        render::TextureDesc& desc = out_texture.desc;
        desc                      = {};
        desc.width                = image.width;
        desc.height               = image.height;
        desc.mips     = settings.mips ? static_cast<u32>(std::bit_width(std::max(image.width, image.height))) : 1u;
        desc.format   = format;
        desc.use      = settings.use;
        desc.base_mip = get_base_mip(desc.width, desc.height, desc.mips, is_compressed);
        if (!render::is_valid_texture(desc)) {
            out_error = "the image has an unsupported size";
            return false;
        }

        out_texture.parts.assign(usize{desc.base_mip} + 1, {});
        for (u32 level = 0; level <= desc.base_mip; ++level) {
            const u32 mip  = desc.base_mip - level;
            const u64 part = render::get_mips_size(desc, mip, level == 0 ? desc.mips : mip + 1);
            if (part > render::MAX_TEXTURE_PART_SIZE) {
                out_error = "a mip is larger than 32 MiB, lower max_size";
                return false;
            }

            out_texture.parts[level].resize(static_cast<usize>(part));
        }

        fill_shared_tables();
        const CompressorOptions options(settings.quality, image.has_alpha);
        u64                     offset = 0;
        for (u32 mip = 0; mip < desc.mips; ++mip) {
            if (mip > 0) {
                image = shrink(image, std::max(image.width / 2, 1u), std::max(image.height / 2, 1u));
            }

            const bool         is_base = mip >= desc.base_mip;
            std::vector<byte>& part    = out_texture.parts[is_base ? 0 : desc.base_mip - mip];
            write_mip(image, settings.use, format, options, part.data() + (is_base ? offset : 0));
            if (is_base) {
                offset = render::align_mip(offset + render::get_mip_size(desc, mip));
            }
        }

        out_error.clear();
        return true;
    }

    bool compile_light_cubemap(
        const std::vector<Image>& images,
        f32                       quality,
        CompiledTexture&          out_texture,
        std::string&              out_error
    ) {
        render::TextureDesc& desc = out_texture.desc;
        desc                      = {};
        desc.width                = images.empty() ? 0 : images.front().width;
        desc.height               = desc.width;
        desc.layers               = 6;
        desc.mips                 = static_cast<u32>(images.size() / 6);
        desc.format               = TextureFormat::Bc6h;
        desc.use                  = TextureUse::Hdr;
        desc.cube                 = true;
        for (usize i = 0; i < images.size(); ++i) {
            const u32 size = std::max(desc.width >> (i / 6), 1u);
            if (images[i].width != size || images[i].height != size || images[i].pixels.size() != usize{size} * size) {
                out_error = "the faces and mips have wrong sizes";
                return false;
            }
        }

        if (images.size() % 6 != 0 || desc.width % BLOCK_SIZE != 0 || !render::is_valid_texture(desc)) {
            out_error = "the cubemap has an unsupported size";
            return false;
        }

        fill_shared_tables();
        const CompressorOptions options(quality, false);
        out_texture.parts.assign(1, {});
        std::vector<byte>& part = out_texture.parts.front();
        part.resize(static_cast<usize>(render::get_mips_size(desc, 0, desc.mips)));
        u64 offset = 0;
        for (u32 mip = 0; mip < desc.mips; ++mip) {
            const u64 mip_size = render::get_mip_size(desc, mip);
            for (u32 face = 0; face < 6; ++face) {
                write_mip(
                    images[usize{mip} * 6 + face],
                    desc.use,
                    desc.format,
                    options,
                    part.data() + offset + mip_size / 6 * face
                );
            }

            offset = render::align_mip(offset + mip_size);
        }

        out_error.clear();
        return true;
    }

} // namespace wmoge::texture_tools
