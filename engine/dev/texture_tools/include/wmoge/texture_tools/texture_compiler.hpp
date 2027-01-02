// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/render/texture_data.hpp>
#include <wmoge/texture_tools/image.hpp>
#include <wmoge/texture_tools/texture_import.generated.hpp>

namespace wmoge::texture_tools {

    /** @brief Texture in the form in which the engine loads it. */
    struct CompiledTexture {
        render::TextureDesc            desc{};
        std::vector<std::vector<byte>> parts{}; ///< The base part with the small mips, then one larger mip each.
    };

    /**
     * @brief Scale, filter and compress an image. Equal inputs give equal results.
     * Return false with a reason if the settings do not fit the image.
     */
    [[nodiscard]] bool
    compile_texture(Image image, const TextureImport& settings, CompiledTexture& out_texture, std::string& out_error);

    /**
     * @brief Compress a cubemap of light that is always loaded completely.
     * @param images The six faces of the largest mip in the order of the engine, then those of the following mips.
     * @param quality Between zero and one, as in `TextureImport`.
     */
    [[nodiscard]] bool compile_light_cubemap(
        const std::vector<Image>& images,
        f32                       quality,
        CompiledTexture&          out_texture,
        std::string&              out_error
    );

} // namespace wmoge::texture_tools
