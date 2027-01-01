// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "textures_internal.hpp"

#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/render/effects.generated.hpp>

namespace wmoge::render::detail {

    struct DecalRecord {
        DecalDesc desc;
        bool      is_loaded = false;
    };

    struct LensFlareRecord {
        static constexpr u32 MAX_ELEMENTS = 16;

        FixedArray<FlareElement, MAX_ELEMENTS> elements; ///< None until the asset is loaded.
    };

    [[nodiscard]] inline Color get_tint(const schema::Optional<Color>& tint) noexcept {
        return tint.present != 0 ? tint.value : Color{1.0f, 1.0f, 1.0f, 1.0f};
    }

    /** @brief Assets of effects that consist only of values. */
    class EffectAssets {
    public:
        static constexpr u32 MAX_DECALS      = 1024;
        static constexpr u32 MAX_LENS_FLARES = 256;

        explicit EffectAssets(Allocator& allocator) noexcept
            : decals(allocator),
              lens_flares(allocator) {}

        Status initialize() noexcept;

        BoundedPool<DecalRecord, Decal>         decals;
        BoundedPool<LensFlareRecord, LensFlare> lens_flares;
    };

    /** @brief Loads `Decal` and `LensFlare` assets by copying their description. */
    template<typename T>
    class EffectLoader final : public asset::AssetLoader {
    public:
        explicit EffectLoader(EffectAssets& assets) noexcept
            : m_assets(assets) {}

        [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
        [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
        void trim(asset::RawHandle handle, u32 level) noexcept override;
        void unload(asset::RawHandle handle) noexcept override;
        void free_slot(asset::RawHandle handle) noexcept override;

    private:
        EffectAssets& m_assets;
    };

    extern template class EffectLoader<Decal>;
    extern template class EffectLoader<LensFlare>;

} // namespace wmoge::render::detail
