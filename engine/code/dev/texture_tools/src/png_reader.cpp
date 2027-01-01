// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_readers_internal.hpp"

#include <algorithm>
#include <cstdlib>

namespace wmoge::texture_tools::detail {

    namespace {

        enum ColorType : u8 {
            Gray      = 0,
            Rgb       = 2,
            Palette   = 3,
            GrayAlpha = 4,
            Rgba      = 6,
        };

        struct Header {
            u32 width      = 0;
            u32 height     = 0;
            u8  bits       = 0; ///< Per channel.
            u8  color_type = 0;

            [[nodiscard]] u32 get_channel_count() const {
                return color_type == Rgb ? 3 : color_type == Rgba ? 4 : color_type == GrayAlpha ? 2 : 1;
            }

            [[nodiscard]] bool is_valid() const {
                const bool is_byte = bits == 8 || bits == 16;
                const bool is_bits = bits == 1 || bits == 2 || bits == 4;
                switch (color_type) {
                    case Gray:
                        return is_byte || is_bits;
                    case Palette:
                        return bits == 8 || is_bits;
                    case Rgb:
                    case GrayAlpha:
                    case Rgba:
                        return is_byte;
                    default:
                        return false;
                }
            }
        };

        [[nodiscard]] u32 get_u32(Span<const byte> data, usize offset) {
            return (u32{get_u8(data, offset)} << 24) | (u32{get_u8(data, offset + 1)} << 16)
                   | (u32{get_u8(data, offset + 2)} << 8) | get_u8(data, offset + 3);
        }

        [[nodiscard]] u32 get_crc(Span<const byte> data) {
            u32 crc = 0xFFFF'FFFF;
            for (const byte value : data) {
                crc ^= std::to_integer<u32>(value);
                for (u32 i = 0; i < 8; ++i) {
                    crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xEDB8'8320 : 0);
                }
            }

            return ~crc;
        }

        /** @brief Undo the prediction of one row from its left and upper neighbors. */
        [[nodiscard]] bool unfilter(u8 filter, Span<byte> row, Span<const byte> above, usize pixel_size) {
            for (usize i = 0; i < row.size(); ++i) {
                const i32 a = i >= pixel_size ? std::to_integer<i32>(row[i - pixel_size]) : 0;
                const i32 b = above.empty() ? 0 : std::to_integer<i32>(above[i]);
                const i32 c = i >= pixel_size && !above.empty() ? std::to_integer<i32>(above[i - pixel_size]) : 0;
                i32       prediction = 0;
                switch (filter) {
                    case 0:
                        return true;
                    case 1:
                        prediction = a;
                        break;
                    case 2:
                        prediction = b;
                        break;
                    case 3:
                        prediction = (a + b) / 2;
                        break;
                    case 4: {
                        const i32 distance_a = std::abs(b - c);
                        const i32 distance_b = std::abs(a - c);
                        const i32 distance_c = std::abs(a + b - 2 * c);
                        prediction           = distance_a <= distance_b && distance_a <= distance_c ? a
                                               : distance_b <= distance_c                           ? b
                                                                                                    : c;
                        break;
                    }
                    default:
                        return false;
                }

                row[i] = static_cast<byte>(std::to_integer<i32>(row[i]) + prediction);
            }

            return true;
        }

        [[nodiscard]] u32 get_sample(Span<const byte> row, usize index, u32 bits) {
            if (bits == 16) {
                return u32{get_u8(row, index * 2)} * 256 + get_u8(row, index * 2 + 1);
            }

            const u32 shift = 8 - bits - static_cast<u32>(index * bits % 8);
            return (u32{get_u8(row, index * bits / 8)} >> shift) & ((1u << bits) - 1);
        }

    } // namespace

    bool read_png(Span<const byte> file, Image& out_image, std::string& out_error) {
        constexpr usize SIGNATURE_SIZE = 8;

        Header            header;
        Span<const byte>  palette;
        Span<const byte>  transparency;
        std::vector<byte> packed;
        ByteReader        reader(file.subspan(std::min(file.size(), SIGNATURE_SIZE)));
        out_error = "the PNG file is damaged";
        for (bool is_first = true, is_last = false; !is_last; is_first = false) {
            Span<const byte> start;
            Span<const byte> chunk;
            Span<const byte> checksum;
            if (!reader.read(4, start)) {
                return false;
            }

            const u32              size = get_u32(start, 0);
            const Span<const byte> rest = reader.get_rest();
            if (size > rest.size() || rest.size() - size < 8 || !reader.read(usize{size} + 4, chunk)
                || !reader.read(4, checksum) || get_crc(chunk) != get_u32(checksum, 0)) {
                return false;
            }

            const std::string      type(reinterpret_cast<const char*>(chunk.data()), 4);
            const Span<const byte> data = chunk.subspan(4);
            if (is_first != (type == "IHDR")) {
                return false;
            }

            if (type == "IHDR") {
                if (size != 13) {
                    return false;
                }

                header = {get_u32(data, 0), get_u32(data, 4), get_u8(data, 8), get_u8(data, 9)};
                if (!header.is_valid() || header.width == 0 || header.height == 0) {
                    return false;
                }

                if (header.width > MAX_IMAGE_SIZE || header.height > MAX_IMAGE_SIZE) {
                    out_error = "the image is larger than 16384 pixels";
                    return false;
                }

                if (get_u8(data, 12) != 0) {
                    out_error = "interlaced PNG files are not supported";
                    return false;
                }
            } else if (type == "PLTE") {
                palette = data;
            } else if (type == "tRNS") {
                transparency = data;
            } else if (type == "IDAT") {
                packed.insert(packed.end(), data.begin(), data.end());
            } else if (type == "IEND") {
                is_last = true;
            } else if ((get_u8(chunk, 0) & 32) == 0) {
                out_error = "the PNG file needs the unknown feature " + type;
                return false;
            }
        }

        const u32         channels   = header.get_channel_count();
        const usize       pixel_bits = usize{channels} * header.bits;
        const usize       row_size   = (header.width * pixel_bits + 7) / 8;
        std::vector<byte> rows((row_size + 1) * header.height);
        if (!inflate_zlib(packed, rows)) {
            return false;
        }

        Image image{.width = header.width, .height = header.height};
        image.has_alpha = header.color_type == GrayAlpha || header.color_type == Rgba || !transparency.empty();
        image.pixels.resize(usize{header.width} * header.height);

        const bool       is_palette = header.color_type == Palette;
        const f32        scale      = 1.0f / static_cast<f32>((1u << header.bits) - 1);
        const usize      color_size = header.color_type == Rgb ? 6 : 2; // Transparent color of images without alpha.
        const bool       has_key    = !is_palette && channels % 2 == 1 && transparency.size() >= color_size;
        Span<const byte> above;
        for (u32 y = 0; y < header.height; ++y) {
            const Span<byte> line = Span<byte>(rows).subspan(y * (row_size + 1), row_size + 1);
            const Span<byte> row  = line.subspan(1);
            if (!unfilter(std::to_integer<u8>(line[0]), row, above, std::max<usize>(pixel_bits / 8, 1))) {
                return false;
            }

            above = row;
            for (u32 x = 0; x < header.width; ++x) {
                u32 samples[4]{};
                for (u32 i = 0; i < channels; ++i) {
                    samples[i] = get_sample(row, usize{x} * channels + i, header.bits);
                }

                Vec4& pixel = image.at(x, y);
                if (is_palette) {
                    const usize entry = usize{samples[0]} * 3;
                    if (entry + 3 > palette.size()) {
                        return false;
                    }

                    const u8 alpha = samples[0] < transparency.size() ? get_u8(transparency, samples[0]) : u8{255};
                    pixel          = Vec4(
                                         static_cast<f32>(get_u8(palette, entry)),
                                         static_cast<f32>(get_u8(palette, entry + 1)),
                                         static_cast<f32>(get_u8(palette, entry + 2)),
                                         static_cast<f32>(alpha)
                                     )
                                     * (1.0f / 255.0f);
                    continue;
                }

                const bool is_gray = channels <= 2;
                const u32  alpha   = samples[channels - 1];
                pixel.x            = static_cast<f32>(samples[0]) * scale;
                pixel.y            = static_cast<f32>(samples[is_gray ? 0 : 1]) * scale;
                pixel.z            = static_cast<f32>(samples[is_gray ? 0 : 2]) * scale;
                pixel.w            = channels % 2 == 0 ? static_cast<f32>(alpha) * scale : 1.0f;
                if (has_key) {
                    bool is_key = true;
                    for (u32 i = 0; i < channels; ++i) {
                        is_key = is_key && samples[i] == get_sample(transparency, i, 16);
                    }

                    pixel.w = is_key ? 0.0f : 1.0f;
                }
            }
        }

        out_image = std::move(image);
        out_error.clear();
        return true;
    }

} // namespace wmoge::texture_tools::detail
