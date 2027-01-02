// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/vec.hpp>

#include <string>
#include <vector>

namespace wmoge::texture_tools {

    /** @brief Image from a file, with the numbers of the file. */
    struct Image {
        u32               width     = 0;
        u32               height    = 0;
        bool              has_alpha = false;
        bool              is_linear = false; ///< Light instead of encoded colors. Values can exceed one.
        std::vector<Vec4> pixels{};          ///< Rows from top to bottom.

        [[nodiscard]] Vec4& at(u32 x, u32 y) { return pixels[usize{y} * width + x]; }
        [[nodiscard]] const Vec4& at(u32 x, u32 y) const { return pixels[usize{y} * width + x]; }
    };

    /** @brief Return whether `read_image` knows this file extension, given in lowercase. */
    [[nodiscard]] bool is_image_extension(StringView extension);

    /**
     * @brief Read a PNG, JPEG, TGA or HDR file.
     * @param extension In lowercase, because TGA files cannot be recognized by their contents.
     * @param[out] out_error Reason of a failure.
     */
    [[nodiscard]] bool
    read_image(Span<const byte> file, StringView extension, Image& out_image, std::string& out_error);

    /** @brief Return a smaller image. Each pixel is the average of the area it covers. */
    [[nodiscard]] Image shrink(const Image& image, u32 width, u32 height);

} // namespace wmoge::texture_tools
