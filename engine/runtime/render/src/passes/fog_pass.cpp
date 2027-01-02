// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "fog_pass_internal.hpp"

#include "../quality_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/fog_apply_cs.generated.hpp>
#include <wmoge/engine/shaders/fog_density_cs.generated.hpp>
#include <wmoge/engine/shaders/fog_light_cs.generated.hpp>
#include <wmoge/engine/shaders/fog_sum_cs.generated.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace apply_shader   = shaders::fog_apply_cs;
        namespace density_shader = shaders::fog_density_cs;
        namespace light_shader   = shaders::fog_light_cs;
        namespace sum_shader     = shaders::fog_sum_cs;

        WG_TWEAKABLE(bool, IS_FOG_ENABLED, true);
        WG_TWEAKABLE(f32, FOG_DISTANCE, 64.0f, 8.0f, 256.0f); ///< Meters. Behind the grid, lamps do not light the fog.
        WG_TWEAKABLE(f32, FOG_BLEND, 0.08f, 0.01f, 1.0f);     ///< Part of the new light. Less hides more noise.

        [[nodiscard]] shaders::scene::FogInfo
        make_info(const HeightFog& fog, const Vec3u& size, const HazeInputs& haze) noexcept {
            return {
                .grid_size     = {static_cast<f32>(size.x), static_cast<f32>(size.y), static_cast<f32>(size.z)},
                .grid_distance = FOG_DISTANCE,
                .albedo        = {fog.albedo.r, fog.albedo.g, fog.albedo.b},
                .density       = std::max(fog.density, 0.0f),
                .base_height   = fog.base_height,
                .falloff       = std::max(fog.falloff, 0.01f),
                .max_distance  = std::max(fog.max_distance, 0.0f),
                .anisotropy    = std::clamp(fog.anisotropy, -0.95f, 0.95f),
                .haze_light    = haze.light,
                .haze_distance = haze.distance,
            };
        }

        /** @brief Run a compute shader with groups of 4 x 4 x 4 cells once for each cell. */
        [[nodiscard]] constexpr Vec3u get_cell_groups(const Vec3u& size) noexcept {
            return {(size.x + 3) / 4, (size.y + 3) / 4, (size.z + 3) / 4};
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_fog_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(IS_FOG_ENABLED);
        panel.tweakable(FOG_DISTANCE);
        panel.tweakable(FOG_BLEND);
    }
#endif

    f32 get_fog_distance() noexcept {
        return IS_FOG_ENABLED ? FOG_DISTANCE : 0.0f;
    }

    Status FogPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(density_shader::DENSITY_PASS, m_density));
        WG_TRY(pipelines.get(light_shader::LIGHT_PASS, m_light));
        WG_TRY(pipelines.get(sum_shader::SUM_PASS, m_sum));
        return pipelines.get(apply_shader::APPLY_PASS, m_apply);
    }

    Result<FogInputs> FogPass::add(
        const FrameBuild& frame,
        const FogVolumes& volumes,
        const HazeInputs& haze,
        ViewHistory&      history
    ) const noexcept {
        const HeightFog& height_fog = frame.scene.get_environment().height_fog;
        if (!IS_FOG_ENABLED || (height_fog.density <= 0.0f && !volumes.has_fog)) {
            if (!haze.volume) {
                return FogInputs{};
            }

            const shaders::scene::FogInfo no_fog{.haze_light = haze.light, .haze_distance = haze.distance};
            const auto                    range = copy_to_frame(frame.system.device, no_fog);
            WG_TRY(range.status());
            return FogInputs{.info = range.value(), .haze = haze.volume};
        }

        RenderSystemState& system     = frame.system;
        rdg::RenderGraph&  graph      = frame.graph;
        const Vec3u        size       = get_fog_grid_size(system.live_settings.fog_quality);
        const auto         info_range = copy_to_frame(system.device, make_info(height_fog, size, haze));
        WG_TRY(info_range.status());
        WG_TRY(history.import_fog(graph, size));
        const shader::BufferRange info        = info_range.value();
        const auto                create_grid = [&](rdg::GraphName name) {
            return graph.create_texture(
                name,
                {
                    .type   = rhi::TextureType::Texture3D,
                    .format = LIGHT_FORMAT,
                    .extent = {.width = size.x, .height = size.y, .depth = size.z},
                }
            );
        };
        const rdg::TextureRef      media    = create_grid("fog media");
        const rdg::TextureRef      emission = create_grid("fog emission");
        const rdg::TextureRef      light    = history.get_new_fog();
        const rdg::TextureRef      old      = history.get_old_fog();
        const rdg::TextureRef      output   = create_grid("fog");
        const shaders::scene::Set1 common   = frame.get_common_set();
        graph.add_pass(
            "fog density",
            [&](rdg::PassBuilder& pass) {
                pass.write(media, rhi::ShaderStage::Compute);
                pass.write(emission, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_density,
             boxes    = volumes.volumes.buffer ? volumes.volumes : frame.view.no_info,
             params   = density_shader::Params{.frame = system.frame}](rdg::PassContext& context) {
                const density_shader::Set2 resources{
                    .fog_info    = info,
                    .fog_volumes = boxes,
                    .media       = context.get_view(media),
                    .emission    = context.get_view(emission),
                };
                run_shader(context, pipeline, get_cell_groups(size), &common, resources, params);
            }
        );

        const rdg::TextureRef      past     = old ? old : system.textures.get_empty_volume();
        const IndirectSet          indirect = frame.get_indirect_set();
        const light_shader::Params light_params{
            .frame       = system.frame,
            .blend       = FOG_BLEND,
            .has_history = old ? 1u : 0u,
        };
        graph.add_pass(
            "fog light",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {media, emission, past}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.write(light, rhi::ShaderStage::Compute);
                indirect.read(pass, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_light](rdg::PassContext& context) {
                light_shader::Set2 resources{};
                indirect.fill(context, resources);
                resources.fog_info = info;
                resources.media    = context.get_view(media);
                resources.emission = context.get_view(emission);
                resources.history  = context.get_view(past);
                resources.output   = context.get_view(light);
                run_shader(context, pipeline, get_cell_groups(size), &common, resources, light_params);
            }
        );

        graph.add_pass(
            "sum up fog",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {media, emission, light}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.write(output, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_sum](rdg::PassContext& context) {
                const sum_shader::Set2 resources{
                    .fog_info = info,
                    .media    = context.get_view(media),
                    .emission = context.get_view(emission),
                    .source   = context.get_view(light),
                    .output   = context.get_view(output),
                };
                run_shader(context, pipeline, {(size.x + 7) / 8, (size.y + 7) / 8, 1}, &common, resources);
            }
        );
        return FogInputs{.info = info, .grid = output, .haze = haze.volume};
    }

    rdg::TextureRef
    FogPass::apply(const FrameBuild& frame, rdg::TextureRef depth, rdg::TextureRef light) const noexcept {
        if (!frame.fog.info.buffer) {
            return light;
        }

        const rdg::TextureRef output = frame.create_image("light in fog", LIGHT_FORMAT);
        const FogSet          fog    = frame.get_fog_set();
        frame.graph.add_pass(
            "apply fog",
            [&](rdg::PassBuilder& pass) {
                pass.read(depth, rhi::ShaderStage::Compute);
                pass.read(light, rhi::ShaderStage::Compute);
                pass.write(output, rhi::ShaderStage::Compute);
                fog.read(pass, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_apply, extent = frame.extent, common = frame.get_common_set()](rdg::PassContext& context) {
                apply_shader::Set2 resources{};
                fog.fill(context, resources);
                resources.depth  = context.get_view(depth);
                resources.light  = context.get_view(light);
                resources.output = context.get_view(output);
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );
        return output;
    }

} // namespace wmoge::render::detail
