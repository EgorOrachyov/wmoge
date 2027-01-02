// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "effect_assets_internal.hpp"

#include "../log_internal.hpp"

#include <wmoge/core/try.hpp>

#include <type_traits>

namespace wmoge::render::detail {

    namespace {

        [[nodiscard]] auto& get_pool(EffectAssets& assets, const Decal*) noexcept {
            return assets.decals;
        }

        [[nodiscard]] auto& get_pool(EffectAssets& assets, const LensFlare*) noexcept {
            return assets.lens_flares;
        }

        template<typename T>
        using Description = std::conditional_t<std::is_same_v<T, Decal>, DecalDesc, LensFlareDesc>;

    } // namespace

    Status EffectAssets::initialize() noexcept {
        WG_TRY(decals.try_reserve(MAX_DECALS, WG_ALLOC_META("decal assets")));
        return lens_flares.try_reserve(MAX_LENS_FLARES, WG_ALLOC_META("lens flare assets"));
    }

    template<typename T>
    asset::RawHandle EffectLoader<T>::reserve(asset::AssetIndex) noexcept {
        const Handle<T> handle = get_pool(m_assets, static_cast<const T*>(nullptr)).try_emplace();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many decal or lens flare assets are loaded");
        }

        return asset::to_raw_handle(handle);
    }

    template<typename T>
    Status EffectLoader<T>::prepare(const asset::LoadContext& load) noexcept {
        if constexpr (std::is_same_v<T, LensFlare>) {
            if (load.template get_description<LensFlareDesc>().elements.view().size() > LensFlareRecord::MAX_ELEMENTS) {
                WG_LOG_ERROR(LOG_RENDER, "A lens flare has more than {} elements", LensFlareRecord::MAX_ELEMENTS);
                return StatusCode::CorruptData;
            }
        }

        return StatusCode::Ok;
    }

    template<typename T>
    Result<asset::LoadStep> EffectLoader<T>::finish(const asset::LoadContext& load) noexcept {
        const auto& desc   = load.template get_description<Description<T>>();
        auto&       record = get_pool(m_assets, static_cast<const T*>(nullptr)).get(asset::to_handle<T>(load.handle));
        if constexpr (std::is_same_v<T, Decal>) {
            record = {.desc = desc, .is_loaded = true};
        } else {
            for (const FlareElement& element : desc.elements) {
                record.elements.push_back(element);
            }
        }

        return asset::LoadStep::Done;
    }

    template<typename T>
    u64 EffectLoader<T>::get_memory_size(asset::RawHandle) const noexcept {
        return 0; // All slots are reserved from the start.
    }

    template<typename T>
    void EffectLoader<T>::trim(asset::RawHandle, u32) noexcept {}

    template<typename T>
    void EffectLoader<T>::unload(asset::RawHandle handle) noexcept {
        get_pool(m_assets, static_cast<const T*>(nullptr)).get(asset::to_handle<T>(handle)) = {};
    }

    template<typename T>
    void EffectLoader<T>::free_slot(asset::RawHandle handle) noexcept {
        get_pool(m_assets, static_cast<const T*>(nullptr)).destroy(asset::to_handle<T>(handle));
    }

    template class EffectLoader<Decal>;
    template class EffectLoader<LensFlare>;

} // namespace wmoge::render::detail
