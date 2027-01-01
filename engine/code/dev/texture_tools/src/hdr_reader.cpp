// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_readers_internal.hpp"

#include <cmath>
#include <cstdio>

namespace wmoge::texture_tools::detail {

    namespace {

        [[nodiscard]] bool read_line(ByteReader& reader, std::string& out_line) {
            constexpr usize MAX_SIZE = 1024;

            out_line.clear();
            u8 value = 0;
            while (out_line.size() < MAX_SIZE && reader.read_u8(value)) {
                if (value == '\n') {
                    return true;
                }

                out_line += static_cast<char>(value);
            }

            return false;
        }

        /** @brief Read the channels of one row, which are stored one after another with runs of equal values. */
        [[nodiscard]] bool read_packed_row(ByteReader& reader, u32 width, std::vector<u8>& out_row) {
            for (u32 channel = 0; channel < 4; ++channel) {
                for (u32 x = 0; x < width;) {
                    u8 count = 0;
                    u8 value = 0;
                    if (!reader.read_u8(count)) {
                        return false;
                    }

                    const bool is_run = count > 128;
                    const u32  length = is_run ? count - 128u : count;
                    if (length == 0 || length > width - x || (is_run && !reader.read_u8(value))) {
                        return false;
                    }

                    for (u32 i = 0; i < length; ++i, ++x) {
                        if (!is_run && !reader.read_u8(value)) {
                            return false;
                        }

                        out_row[usize{x} * 4 + channel] = value;
                    }
                }
            }

            return true;
        }

    } // namespace

    bool read_hdr(Span<const byte> file, Image& out_image, std::string& out_error) {
        ByteReader  reader(file);
        std::string line;
        out_error      = "the HDR file is damaged";
        bool is_rgbe   = false;
        bool is_header = read_line(reader, line);
        while (is_header && read_line(reader, line) && !line.empty()) {
            is_rgbe = is_rgbe || line == "FORMAT=32-bit_rle_rgbe";
        }

        u32 width  = 0;
        u32 height = 0;
        if (!read_line(reader, line)) {
            return false;
        }

#if defined(_MSC_VER)
        const int count = sscanf_s(line.c_str(), "-Y %u +X %u", &height, &width);
#else
        const int count = std::sscanf(line.c_str(), "-Y %u +X %u", &height, &width);
#endif
        if (!is_rgbe || count != 2) {
            out_error = "only HDR files with RGBE pixels from the top left are supported";
            return false;
        }

        if (width == 0 || height == 0) {
            return false;
        }

        if (width > MAX_IMAGE_SIZE || height > MAX_IMAGE_SIZE) {
            out_error = "the image is larger than 16384 pixels";
            return false;
        }

        Image image{.width = width, .height = height, .has_alpha = false, .is_linear = true};
        image.pixels.resize(usize{width} * height);
        std::vector<u8> row(usize{width} * 4);
        for (u32 y = 0; y < height; ++y) {
            const Span<const byte> rest      = reader.get_rest();
            const bool             is_packed = rest.size() >= 4 && get_u8(rest, 0) == 2 && get_u8(rest, 1) == 2
                                               && get_u8(rest, 2) * 256u + get_u8(rest, 3) == width && width >= 8;
            Span<const byte>       data;
            if (is_packed) {
                if (!reader.read(4, data) || !read_packed_row(reader, width, row)) {
                    return false;
                }
            } else if (reader.read(row.size(), data)) {
                std::memcpy(row.data(), data.data(), row.size());
            } else {
                return false;
            }

            for (u32 x = 0; x < width; ++x) {
                const u8* const pixel = row.data() + usize{x} * 4;
                const f32       scale = pixel[3] == 0 ? 0.0f : std::ldexp(1.0f, pixel[3] - 128 - 8);
                image.at(x, y)        = {
                    static_cast<f32>(pixel[0]) * scale,
                    static_cast<f32>(pixel[1]) * scale,
                    static_cast<f32>(pixel[2]) * scale,
                    1.0f,
                };
            }
        }

        out_image = std::move(image);
        out_error.clear();
        return true;
    }

} // namespace wmoge::texture_tools::detail
