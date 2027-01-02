// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "depth_of_field_pass_internal.hpp"

#include "../debug/debug_state_internal.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/depth_of_field_cs.generated.hpp>

#include <algorithm>
#include <cmath>

namespace wmoge::render::detail {

    namespace {

        namespace shader = shaders::depth_of_field_cs;

        WG_TWEAKABLE(f32, FOCUS_MAX_RADIUS, 0.025f, 0.0f, 0.1f); ///< Part of the image height.

        /** @brief Textures of one pass. Unused ones are black. */
        struct Images {
            rdg::TextureRef source;
            rdg::TextureRef far_part;
            rdg::TextureRef near_part;
            rdg::TextureRef tiles;
            rdg::TextureRef output;
        };

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_focus_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.heading("Depth of field");
        panel.tweakable(FOCUS_MAX_RADIUS);
    }
#endif

    FocusValues get_focus_values(const ViewState& view, const DepthOfField& settings) noexcept {
        constexpr f32 SENSOR_HEIGHT = 0.024f;
        const f32     focal_length  = SENSOR_HEIGHT * 0.5f * view.size_scale;
        const f32     near_distance = view.gpu.near_distance;
        const f32     distance      = std::max({settings.focus_distance, near_distance * 1.01f, focal_length * 1.01f});

        // Diameter of the blur on the sensor for a point that is infinitely far away.
        const f32 diameter =
            focal_length * focal_length / (std::max(settings.f_stop, 0.1f) * (distance - focal_length));
        return {.strength = diameter * 0.5f / SENSOR_HEIGHT, .focus_depth = near_distance / distance};
    }

    Status DepthOfFieldPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(shader::PREPARE_PASS, m_prepare));
        WG_TRY(pipelines.get(shader::MEASURE_PASS, m_measure));
        WG_TRY(pipelines.get(shader::SPREAD_PASS, m_spread));
        WG_TRY(pipelines.get(shader::BLUR_PASS, m_blur));
        WG_TRY(pipelines.get(shader::FILL_PASS, m_fill));
        return pipelines.get(shader::COMBINE_PASS, m_combine);
    }

    DepthOfFieldPass::Result DepthOfFieldPass::add(
        const FrameBuild&    frame,
        rdg::TextureRef      image,
        const rhi::Extent3D& extent,
        rdg::TextureRef      depth,
        const DepthOfField&  settings
    ) const noexcept {
        if (!settings.enabled || FOCUS_MAX_RADIUS <= 0.0f) {
            return {.image = image};
        }

        const rhi::Extent3D half{.width = std::max(extent.width / 2, 1u), .height = std::max(extent.height / 2, 1u)};
        const f32           half_height = static_cast<f32>(extent.height) * 0.5f;

        // A blur reaches at most into the next tile.
        const u32           tile_size = std::max(static_cast<u32>(std::ceil(FOCUS_MAX_RADIUS * half_height)), 1u);
        const rhi::Extent3D tile_count{
            .width  = (half.width + tile_size - 1) / tile_size,
            .height = (half.height + tile_size - 1) / tile_size,
        };
        const FocusValues     focus  = get_focus_values(frame.view, settings);
        const rdg::TextureRef black  = frame.system.textures.get_black();
        const auto            create = [&](rdg::GraphName name, const rhi::Extent3D& size) {
            return frame.graph.create_texture(name, {.format = LIGHT_FORMAT, .extent = size});
        };
        const auto add_pass = [&](rdg::GraphName             name,
                                  rhi::ComputePipelineHandle pipeline,
                                  const Images&              images,
                                  const rhi::Extent3D&       size,
                                  bool                       is_near) {
            const shader::Params params{
                .size        = {size.width, size.height},
                .image_size  = {extent.width, extent.height},
                .strength    = focus.strength,
                .focus_depth = focus.focus_depth,
                .max_radius  = FOCUS_MAX_RADIUS,
                .half_height = half_height,
                .tile_size   = tile_size,
                .blade_count = settings.blade_count,
                .is_near     = is_near ? 1u : 0u,
            };
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                    for (const rdg::TextureRef texture :
                         {images.source, images.far_part, images.near_part, images.tiles, depth}) {
                        pass.read(texture, rhi::ShaderStage::Compute);
                    }

                    pass.write(images.output, rhi::ShaderStage::Compute);
                },
                [=,
                 sampler = frame.system.textures.get_linear_clamp(),
                 common  = frame.get_common_set()](rdg::PassContext& context) {
                    const shader::Set2 resources{
                        .source       = context.get_view(images.source),
                        .far_part     = context.get_view(images.far_part),
                        .near_part    = context.get_view(images.near_part),
                        .tiles        = context.get_view(images.tiles),
                        .depth        = context.get_view(depth),
                        .linear_clamp = sampler,
                        .output       = context.get_view(images.output),
                    };
                    run_image_shader(context, pipeline, size, &common, resources, params);
                }
            );
            return images.output;
        };
        const auto get_images = [&](rdg::TextureRef source, rdg::TextureRef output) {
            return Images{
                .source    = source,
                .far_part  = black,
                .near_part = black,
                .tiles     = black,
                .output    = output,
            };
        };

        const rdg::TextureRef prepared =
            add_pass("prepare focus", m_prepare, get_images(image, create("focus", half)), half, false);
        const rdg::TextureRef measured = add_pass(
            "measure near blur",
            m_measure,
            get_images(prepared, create("near blur of tiles", tile_count)),
            tile_count,
            true
        );
        const rdg::TextureRef tiles = add_pass(
            "spread near blur",
            m_spread,
            get_images(measured, create("near blur around tiles", tile_count)),
            tile_count,
            true
        );
        const auto blur = [&](rdg::GraphName name, bool is_near) {
            Images images                 = get_images(prepared, create("blur with gaps", half));
            images.tiles                  = tiles;
            const rdg::TextureRef blurred = add_pass("blur", m_blur, images, half, is_near);
            return add_pass("fill blur", m_fill, get_images(blurred, create(name, half)), half, is_near);
        };
        const rdg::TextureRef far_part  = blur("far blur", false);
        const rdg::TextureRef near_part = blur("near blur", true);

        Images images    = get_images(image, create("focused image", extent));
        images.far_part  = far_part;
        images.near_part = near_part;
        return {
            .image     = add_pass("combine blur", m_combine, images, extent, false),
            .near_part = near_part,
            .far_part  = far_part,
        };
    }

} // namespace wmoge::render::detail
