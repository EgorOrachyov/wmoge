// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "textures_internal.hpp"

#include <wmoge/asset/asset_loader.hpp>

namespace wmoge::render::detail {

    /** @brief Loads `Texture` assets. The base part holds the small mips, each level one more. */
    class TextureLoader final : public asset::AssetLoader {
    public:
        explicit TextureLoader(Textures& textures) noexcept
            : m_textures(textures) {}

        [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
        [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
        void trim(asset::RawHandle handle, u32 level) noexcept override;
        void unload(asset::RawHandle handle) noexcept override;
        void free_slot(asset::RawHandle handle) noexcept override;

    private:
        Textures& m_textures;
    };

} // namespace wmoge::render::detail
