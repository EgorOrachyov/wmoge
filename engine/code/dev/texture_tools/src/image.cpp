// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_readers_internal.hpp"

#include <algorithm>
#include <cmath>

namespace wmoge::texture_tools {

    namespace {

        /** @brief Shrink along one axis. Each result covers a range of source pixels, the outer ones in part. */
        [[nodiscard]] Image shrink_axis(const Image& image, u32 size, bool is_vertical) {
            const u32 source_size = is_vertical ? image.height : image.width;
            if (size == source_size) {
                return image;
            }

            Image result{
                .width     = is_vertical ? image.width : size,
                .height    = is_vertical ? size : image.height,
                .has_alpha = image.has_alpha,
                .is_linear = image.is_linear,
            };
            result.pixels.resize(usize{result.width} * result.height);
            const f32 ratio = static_cast<f32>(source_size) / static_cast<f32>(size);
            for (u32 i = 0; i < size; ++i) {
                const f32 begin = static_cast<f32>(i) * ratio;
                const f32 end   = std::min(static_cast<f32>(i + 1) * ratio, static_cast<f32>(source_size));
                const u32 last  = std::min(static_cast<u32>(std::ceil(end)), source_size);
                for (u32 j = static_cast<u32>(begin); j < last; ++j) {
                    const f32 covered = std::min(end, static_cast<f32>(j + 1)) - std::max(begin, static_cast<f32>(j));
                    const f32 weight  = covered / (end - begin);
                    if (is_vertical) {
                        for (u32 x = 0; x < image.width; ++x) {
                            result.at(x, i) += image.at(x, j) * weight;
                        }
                    } else {
                        for (u32 y = 0; y < image.height; ++y) {
                            result.at(i, y) += image.at(j, y) * weight;
                        }
                    }
                }
            }

            return result;
        }

    } // namespace

    bool is_image_extension(StringView extension) {
        return extension == "png" || extension == "tga" || extension == "hdr";
    }

    bool read_image(Span<const byte> file, StringView extension, Image& out_image, std::string& out_error) {
        constexpr byte PNG[] = {byte{0x89}, byte{'P'}, byte{'N'}, byte{'G'}, byte{13}, byte{10}, byte{26}, byte{10}};

        const auto starts_with = [&](Span<const byte> start) {
            return file.size() >= start.size() && std::ranges::equal(file.first(start.size()), start);
        };
        if (starts_with(PNG)) {
            return detail::read_png(file, out_image, out_error);
        }

        if (starts_with(std::as_bytes(Span<const char>("#?", 2)))) {
            return detail::read_hdr(file, out_image, out_error);
        }

        if (extension == "tga") {
            return detail::read_tga(file, out_image, out_error);
        }

        out_error = "the file is no PNG, TGA or HDR image";
        return false;
    }

    Image shrink(const Image& image, u32 width, u32 height) {
        return shrink_axis(
            shrink_axis(image, std::min(height, image.height), true),
            std::min(width, image.width),
            false
        );
    }

} // namespace wmoge::texture_tools
