// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_readers_internal.hpp"

namespace wmoge::texture_tools::detail {

    bool read_tga(Span<const byte> file, Image& out_image, std::string& out_error) {
        ByteReader       reader(file);
        Span<const byte> header;
        Span<const byte> skipped;
        out_error = "the TGA file is damaged";
        if (!reader.read(18, header) || !reader.read(get_u8(header, 0), skipped)) {
            return false;
        }

        const u8   type    = get_u8(header, 2);
        const u32  width   = get_u8(header, 12) + get_u8(header, 13) * 256u;
        const u32  height  = get_u8(header, 14) + get_u8(header, 15) * 256u;
        const u32  size    = get_u8(header, 16) / 8u;
        const u8   flags   = get_u8(header, 17);
        const bool is_gray = type == 3 || type == 11;
        const bool is_rgb  = type == 2 || type == 10;
        const bool is_rle  = type >= 9;
        if (get_u8(header, 1) != 0 || (!is_gray && !is_rgb)
            || size
                   != (is_gray     ? 1u
                       : size == 4 ? 4u
                                   : 3u)
            || get_u8(header, 16) % 8 != 0) {
            out_error = "only TGA files with gray, 24-bit or 32-bit pixels are supported";
            return false;
        }

        if (width == 0 || height == 0) {
            return false;
        }

        if (width > MAX_IMAGE_SIZE || height > MAX_IMAGE_SIZE) {
            out_error = "the image is larger than 16384 pixels";
            return false;
        }

        Image image{.width = width, .height = height, .has_alpha = size == 4};
        image.pixels.resize(usize{width} * height);

        u32              literal_count = is_rle ? 0 : width * height;
        u32              repeat_count  = 0;
        Span<const byte> value;
        for (u32 i = 0; i < width * height; ++i) {
            if (literal_count == 0 && repeat_count == 0) {
                u8 packet = 0;
                if (!reader.read_u8(packet)) {
                    return false;
                }

                const u32 count = (packet & 127u) + 1;
                if ((packet & 128) == 0) {
                    literal_count = count;
                } else if (reader.read(size, value)) {
                    repeat_count = count;
                } else {
                    return false;
                }
            }

            if (repeat_count > 0) {
                --repeat_count;
            } else if (reader.read(size, value)) {
                --literal_count;
            } else {
                return false;
            }

            const u32 column = i % width;
            const u32 row    = i / width;
            const u32 x      = (flags & 16) != 0 ? width - 1 - column : column;
            const u32 y      = (flags & 32) != 0 ? row : height - 1 - row;
            const u8  blue   = get_u8(value, 0);
            const u8  green  = is_gray ? blue : get_u8(value, 1);
            const u8  red    = is_gray ? blue : get_u8(value, 2);
            const u8  alpha  = size == 4 ? get_u8(value, 3) : u8{255};
            image.at(x, y) =
                Vec4(static_cast<f32>(red), static_cast<f32>(green), static_cast<f32>(blue), static_cast<f32>(alpha))
                * (1.0f / 255.0f);
        }

        out_image = std::move(image);
        out_error.clear();
        return true;
    }

} // namespace wmoge::texture_tools::detail
