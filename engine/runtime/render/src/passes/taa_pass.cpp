// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "taa_pass_internal.hpp"

#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/taa_cs.generated.hpp>

#include <cmath>

namespace wmoge::render::detail {

    namespace {

        namespace shader = shaders::taa_cs;

        WG_TWEAKABLE(f32, TAA_BLEND, 0.08f, 0.01f, 1.0f);
        WG_TWEAKABLE(f32, TAA_RANGE, 1.25f, 0.25f, 4.0f);
        WG_TWEAKABLE(f32, TAA_REACTIVE, 0.5f, 0.0f, 1.0f);

        /** @brief Return a number of a sequence that fills the range from zero to one evenly. */
        [[nodiscard]] f32 get_halton(u32 index, u32 base) noexcept {
            f32 result = 0.0f;
            f32 part   = 1.0f;
            for (; index > 0; index /= base) {
                part /= static_cast<f32>(base);
                result += part * static_cast<f32>(index % base);
            }

            return result;
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_taa_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.heading("Antialiasing");
        panel.tweakable(TAA_BLEND);
        panel.tweakable(TAA_RANGE);
        panel.tweakable(TAA_REACTIVE);
    }
#endif

    Jitter get_jitter(u32 frame, f32 scale) noexcept {
        // Each pixel of the result needs the same number of positions.
        constexpr f32 POSITION_COUNT = 8.0f;
        const u32     count          = static_cast<u32>(std::ceil(POSITION_COUNT / (scale * scale)));
        const u32     index          = frame % count + 1;
        return {.offset = {get_halton(index, 2) - 0.5f, get_halton(index, 3) - 0.5f}, .count = count};
    }

    Status TaaPass::initialize(PipelineCache& pipelines) noexcept {
        return pipelines.get(shader::TAA_PASS, m_pipeline);
    }

    rdg::TextureRef
    TaaPass::add(const FrameBuild& frame, const Inputs& inputs, const ViewHistory& history) const noexcept {
        const rdg::TextureRef old_image = history.get_old_image();
        const rdg::TextureRef old       = old_image ? old_image : frame.system.textures.get_black();
        const rdg::TextureRef output    = history.get_new_image();
        const shader::Params  params{
            .has_history = old_image ? 1u : 0u,
            .blend       = TAA_BLEND,
            .range       = TAA_RANGE,
            .reactive    = TAA_REACTIVE,
        };
        frame.graph.add_pass(
            "taa",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture :
                     {inputs.light, inputs.depth, inputs.motion, inputs.reactive, old}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.write(output, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_pipeline,
             sampler  = frame.system.textures.get_linear_clamp(),
             extent   = frame.extent,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const shader::Set2 resources{
                    .light         = context.get_view(inputs.light),
                    .depth         = context.get_view(inputs.depth),
                    .motion        = context.get_view(inputs.motion),
                    .reactive_mask = context.get_view(inputs.reactive),
                    .history       = context.get_view(old),
                    .linear_clamp  = sampler,
                    .output        = context.get_view(output),
                };
                run_image_shader(context, pipeline, extent, &common, resources, params);
            }
        );
        return output;
    }

} // namespace wmoge::render::detail
