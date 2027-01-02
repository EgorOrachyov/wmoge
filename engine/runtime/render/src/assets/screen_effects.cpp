// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "screen_effects_internal.hpp"

#include "../log_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/screen_effect_cs.generated.hpp>

namespace wmoge::render::detail {

    namespace {

        [[nodiscard]] Handle<ScreenEffect> get_effect(asset::RawHandle handle) noexcept {
            return asset::to_handle<ScreenEffect>(handle);
        }

        [[nodiscard]] bool is_valid(const ScreenEffectDesc& desc) noexcept {
            usize value_count = 0;
            for (const MaterialParameter& parameter : desc.parameters) {
                const usize size = parameter.value.view().size();
                if (size == 0 || size > 4) {
                    return false;
                }

                value_count += size;
            }

            return value_count <= ScreenEffects::PARAMETER_COUNT
                   && desc.textures.view().size() <= ScreenEffects::TEXTURE_COUNT
                   && desc.point <= ScreenEffectPoint::AfterToneMapping;
        }

    } // namespace

    Status ScreenEffects::initialize() noexcept {
        return m_effects.try_reserve(MAX_EFFECTS, WG_ALLOC_META("screen effects"));
    }

    void ScreenEffects::shutdown() noexcept {
        m_effects.for_each([&](Handle<ScreenEffect>, ScreenEffectRecord& record) {
            destroy_pipeline(m_device, record.pipeline);
        });
    }

    Handle<ScreenEffect> ScreenEffects::reserve() noexcept {
        const Handle<ScreenEffect> effect = m_effects.try_emplace();
        if (!effect) {
            WG_LOG_ERROR(LOG_RENDER, "Too many screen effects, the limit is {}", MAX_EFFECTS);
        }

        return effect;
    }

    Status ScreenEffects::prepare(
        Handle<ScreenEffect>    effect,
        const ScreenEffectDesc& desc,
        Span<const byte>        library
    ) noexcept {
        if (!is_valid(desc)) {
            return StatusCode::CorruptData;
        }

        const auto shaders = shader::ShaderLibrary::open(library);
        WG_TRY(shaders.status());
        const auto pipeline =
            create_compute_pipeline(m_device, shaders.value(), wmoge::shaders::screen_effect_cs::EFFECT_PASS);
        WG_TRY(pipeline.status());
        m_effects.get(effect).pipeline = pipeline.value();
        return StatusCode::Ok;
    }

    void ScreenEffects::open(Handle<ScreenEffect> effect, const ScreenEffectDesc& desc) noexcept {
        m_effects.get(effect).desc = &desc;
    }

    void ScreenEffects::close(Handle<ScreenEffect> effect) noexcept {
        ScreenEffectRecord& record = m_effects.get(effect);
        record.desc                = nullptr;
        destroy_pipeline(m_device, record.pipeline);
    }

    void ScreenEffects::destroy(Handle<ScreenEffect> effect) noexcept {
        close(effect);
        m_effects.destroy(effect);
    }

    const ScreenEffectRecord* ScreenEffects::find(Handle<ScreenEffect> effect) const noexcept {
        const ScreenEffectRecord* const record = m_effects.find(effect);
        return record != nullptr && record->desc != nullptr ? record : nullptr;
    }

    asset::RawHandle ScreenEffectLoader::reserve(asset::AssetIndex) noexcept {
        return asset::to_raw_handle(m_effects.reserve());
    }

    Status ScreenEffectLoader::prepare(const asset::LoadContext& load) noexcept {
        WG_PROFILE_SCOPE("ScreenEffectLoader::prepare");
        if (load.level != 0) {
            return StatusCode::CorruptData;
        }

        return m_effects.prepare(get_effect(load.handle), load.get_description<ScreenEffectDesc>(), load.part);
    }

    Result<asset::LoadStep> ScreenEffectLoader::finish(const asset::LoadContext& load) noexcept {
        m_effects.open(get_effect(load.handle), load.get_description<ScreenEffectDesc>());
        return asset::LoadStep::Done;
    }

    u64 ScreenEffectLoader::get_memory_size(asset::RawHandle) const noexcept {
        return 0; // The driver does not report the size of pipelines.
    }

    void ScreenEffectLoader::trim(asset::RawHandle, u32) noexcept {}

    void ScreenEffectLoader::unload(asset::RawHandle handle) noexcept {
        m_effects.close(get_effect(handle));
    }

    void ScreenEffectLoader::free_slot(asset::RawHandle handle) noexcept {
        m_effects.destroy(get_effect(handle));
    }

} // namespace wmoge::render::detail
