// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../pipelines_internal.hpp"

#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/screen_effect.generated.hpp>

namespace wmoge::render::detail {

    struct ScreenEffectRecord {
        const ScreenEffectDesc*    desc = nullptr; ///< Null until the asset is loaded.
        rhi::ComputePipelineHandle pipeline;
    };

    /** @brief Image effects that were made from graphs. */
    class ScreenEffects {
    public:
        static constexpr u32 MAX_EFFECTS     = 256;
        static constexpr u32 PARAMETER_COUNT = 64;
        static constexpr u32 TEXTURE_COUNT   = 16;

        ScreenEffects(Allocator& allocator, rhi::Device& device) noexcept
            : m_device(device),
              m_effects(allocator) {}

        Status initialize() noexcept;
        void shutdown() noexcept;

        /** @brief Return null if all slots are in use. */
        [[nodiscard]] Handle<ScreenEffect> reserve() noexcept;

        /** @brief Check the description and create the pipeline of a reserved effect on any thread. */
        Status prepare(Handle<ScreenEffect> effect, const ScreenEffectDesc& desc, Span<const byte> library) noexcept;

        /** @brief Add the description, which must stay valid until the effect is closed. */
        void open(Handle<ScreenEffect> effect, const ScreenEffectDesc& desc) noexcept;
        void close(Handle<ScreenEffect> effect) noexcept;
        void destroy(Handle<ScreenEffect> effect) noexcept;

        /** @brief Return null if the effect does not exist or is not loaded. */
        [[nodiscard]] const ScreenEffectRecord* find(Handle<ScreenEffect> effect) const noexcept;

        /** @brief Call a function with the description of each loaded effect. */
        template<typename F>
        void for_each(F&& visit) {
            m_effects.for_each([&](Handle<ScreenEffect>, const ScreenEffectRecord& record) {
                if (record.desc != nullptr) {
                    visit(*record.desc);
                }
            });
        }

    private:
        rhi::Device&                                  m_device;
        BoundedPool<ScreenEffectRecord, ScreenEffect> m_effects;
    };

    class ScreenEffectLoader final : public asset::AssetLoader {
    public:
        explicit ScreenEffectLoader(ScreenEffects& effects) noexcept
            : m_effects(effects) {}

        [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
        [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
        void trim(asset::RawHandle handle, u32 level) noexcept override;
        void unload(asset::RawHandle handle) noexcept override;
        void free_slot(asset::RawHandle handle) noexcept override;

    private:
        ScreenEffects& m_effects;
    };

} // namespace wmoge::render::detail
