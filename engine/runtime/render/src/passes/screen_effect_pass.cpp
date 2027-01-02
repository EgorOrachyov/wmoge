// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "screen_effect_pass_internal.hpp"

#include "../log_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/screen_effect_cs.generated.hpp>

#include <algorithm>
#include <iterator>

namespace wmoge::render::detail {

    namespace {

        namespace shader_info = shaders::screen_effect_cs;
        using shader_info::ScreenEffectValues;

        static_assert(std::size(ScreenEffectValues{}.parameters) == ScreenEffects::PARAMETER_COUNT);
        static_assert(std::size(ScreenEffectValues{}.textures) == ScreenEffects::TEXTURE_COUNT);

        /** @brief Return false if an override does not exist in the effect. */
        [[nodiscard]] bool get_values(
            const ScreenEffectDesc&   desc,
            const ActiveScreenEffect& active,
            const Textures&           textures,
            ScreenEffectValues&       out_values
        ) noexcept {
            u32   offset     = 0;
            usize used_count = 0;
            for (const MaterialParameter& parameter : desc.parameters) {
                const Span<const f32> initial = parameter.value.view();
                std::ranges::copy(initial, out_values.parameters + offset);
                for (const EffectValue& changed : active.parameters) {
                    if (changed.name == parameter.name) {
                        const f32 numbers[] = {changed.value.x, changed.value.y, changed.value.z, changed.value.w};
                        std::copy_n(numbers, initial.size(), out_values.parameters + offset);
                        ++used_count;
                    }
                }

                offset += static_cast<u32>(initial.size());
            }

            u32 slot = 0;
            for (const MaterialTextureSlot& texture : desc.textures) {
                out_values.textures[slot++] = textures.get_shader_index(texture.texture.handle(), texture.use)
                                              | (textures.get_sampler_index(texture.filter, texture.wrap) << 16);
            }

            return used_count == active.parameters.size();
        }

    } // namespace

    void ScreenEffectPass::select(const RenderSystemState& system, Span<const ActiveScreenEffect> effects) noexcept {
        m_active.clear();
        bool has_dropped = false;
        for (const ActiveScreenEffect& effect : effects) {
            if (effect.strength > 0.0f && system.screen_effects.find(effect.effect) != nullptr) {
                has_dropped = m_active.try_push_back(&effect) == nullptr || has_dropped;
            }
        }

        if (has_dropped && !m_has_dropped) {
            WG_LOG_WARNING(LOG_RENDER, "Only {} screen effects can be active at once", MAX_ACTIVE);
        }

        // Effects with the same priority keep their order.
        m_has_dropped = has_dropped;
        std::ranges::sort(m_active, [](const ActiveScreenEffect* a, const ActiveScreenEffect* b) {
            return a->priority != b->priority ? a->priority < b->priority : a < b;
        });
    }

    Status ScreenEffectPass::add(
        const FrameBuild& frame,
        ScreenEffectPoint point,
        const Inputs&     inputs,
        rdg::TextureRef&  in_out_image
    ) noexcept {
        WG_PROFILE_SCOPE("ScreenEffectPass::add");
        const Textures& textures = frame.system.textures;
        for (const ActiveScreenEffect* const active : m_active) {
            const ScreenEffectRecord& effect = *frame.system.screen_effects.find(active->effect);
            if (effect.desc->point != point) {
                continue;
            }

            ScreenEffectValues values{};
            if (!get_values(*effect.desc, *active, textures, values) && !m_has_unknown_value) {
                WG_LOG_WARNING(LOG_RENDER, "A screen effect does not have the parameter that should change");
                m_has_unknown_value = true;
            }

            const auto memory = copy_to_frame(frame.system.device, values);
            WG_TRY(memory.status());
            const rhi::Extent3D       extent = inputs.extent;
            const shader_info::Params params{
                .size       = {extent.width, extent.height},
                .strength   = std::min(active->strength, 1.0f),
                .has_normal = inputs.normal ? 1u : 0u,
            };
            const rdg::TextureRef image  = in_out_image;
            const rdg::TextureRef normal = inputs.normal ? inputs.normal : textures.get_black();
            const rdg::TextureRef output =
                frame.graph.create_texture("screen effect", {.format = LIGHT_FORMAT, .extent = extent});
            frame.graph.add_pass(
                "screen effect",
                [&](rdg::PassBuilder& pass) {
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                    for (const rdg::TextureRef texture : {image, inputs.depth, normal}) {
                        pass.read(texture, rhi::ShaderStage::Compute);
                    }

                    pass.write(output, rhi::ShaderStage::Compute);
                },
                [=,
                 pipeline = effect.pipeline,
                 depth    = inputs.depth,
                 buffer   = memory.value(),
                 sampler  = textures.get_linear_clamp(),
                 common   = frame.get_common_set()](rdg::PassContext& context) {
                    const shader_info::Set2 resources{
                        .image        = context.get_view(image),
                        .depth        = context.get_view(depth),
                        .normal       = context.get_view(normal),
                        .values       = buffer,
                        .linear_clamp = sampler,
                        .output       = context.get_view(output),
                    };
                    run_image_shader(context, pipeline, extent, &common, resources, params);
                }
            );
            in_out_image = output;
        }

        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
