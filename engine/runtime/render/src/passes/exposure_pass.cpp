// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "exposure_pass_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/exposure_cs.generated.hpp>

#include <algorithm>
#include <cmath>

namespace wmoge::render::detail {

    namespace {

        namespace exposure_shader = shaders::exposure_cs;

        constexpr u64 HISTOGRAM_SIZE = 128 * sizeof(u32);
        constexpr u32 GROUP_SIZE     = 32; ///< Pixels of the image.
        constexpr f32 INSTANT        = 1000.0f;

        WG_TWEAKABLE(f32, EXPOSURE_LOW_PART, 0.4f, 0.0f, 0.9f);
        WG_TWEAKABLE(f32, EXPOSURE_HIGH_PART, 0.95f, 0.1f, 1.0f);

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_exposure_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.heading("Exposure");
        panel.tweakable(EXPOSURE_LOW_PART);
        panel.tweakable(EXPOSURE_HIGH_PART);
    }
#endif

    f32 get_exposure_factor(f32 ev) noexcept {
        return 1.0f / (1.2f * std::exp2(ev));
    }

    Status ExposurePass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(exposure_shader::COUNT_PASS, m_count));
        return pipelines.get(exposure_shader::ADAPT_PASS, m_adapt);
    }

    Status ExposurePass::add(
        const FrameBuild&    frame,
        rdg::TextureRef      light,
        const rhi::Extent3D& extent,
        const Exposure&      settings,
        const ViewHistory&   history,
        f32                  delta_time,
        bool                 is_cut,
        ExposureResult&      out_result
    ) const noexcept {
        if (settings.mode == ExposureMode::Fixed) {
            const f32  exposure = frame.view.gpu.exposure;
            const auto constant = copy_to_frame(
                frame.system.device,
                shaders::exposure::ExposureState{.exposure = exposure, .previous_exposure = exposure}
            );
            WG_TRY(constant.status());
            out_result = {.constant = constant.value()};
            return StatusCode::Ok;
        }

        const exposure_shader::Params params{
            .size         = {extent.width, extent.height},
            .min_ev       = settings.min_ev,
            .max_ev       = std::max(settings.min_ev, settings.max_ev),
            .compensation = settings.compensation,
            .max_rise     = is_cut ? INSTANT : settings.speed_up * delta_time,
            .max_fall     = is_cut ? INSTANT : settings.speed_down * delta_time,
            .low_part     = std::min(f32{EXPOSURE_LOW_PART}, EXPOSURE_HIGH_PART - 0.01f),
            .high_part    = EXPOSURE_HIGH_PART,
        };
        const rdg::BufferRef histogram = frame.graph.create_buffer("histogram", {.size = HISTOGRAM_SIZE});
        const rdg::BufferRef state     = history.exposure_state.ref;
        frame.graph.add_pass(
            "clear histogram",
            [&](rdg::PassBuilder& pass) { pass.copy_destination(histogram); },
            [=](rdg::PassContext& context) {
                context.get_command_buffer().fill_buffer(context.get_buffer(histogram), 0, HISTOGRAM_SIZE, 0);
            }
        );

        const auto add_pass = [&](rdg::GraphName name, rhi::ComputePipelineHandle pipeline, const Vec2u& groups) {
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    pass.read(light, rhi::ShaderStage::Compute);
                    pass.write(histogram, rhi::ShaderStage::Compute);
                    pass.write(state, rhi::ShaderStage::Compute);
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                },
                [=, common = frame.get_common_set()](rdg::PassContext& context) {
                    const exposure_shader::Set2 resources{
                        .image     = context.get_view(light),
                        .histogram = {.buffer = context.get_buffer(histogram), .size = HISTOGRAM_SIZE},
                        .state     = {.buffer = context.get_buffer(state)},
                    };
                    run_shader(context, pipeline, {groups.x, groups.y, 1}, &common, resources, params);
                }
            );
        };
        add_pass(
            "count brightness",
            m_count,
            {(extent.width + GROUP_SIZE - 1) / GROUP_SIZE, (extent.height + GROUP_SIZE - 1) / GROUP_SIZE}
        );
        add_pass("adapt exposure", m_adapt, {1, 1});
        out_result = {.state = state, .state_buffer = history.exposure_state.handle, .histogram = histogram};
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
