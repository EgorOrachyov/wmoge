// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "cloud_pass_internal.hpp"

#include "../quality_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/cloud_noise_cs.generated.hpp>
#include <wmoge/engine/shaders/cloud_shadow_cs.generated.hpp>
#include <wmoge/engine/shaders/clouds_cs.generated.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace cloud_shader  = shaders::clouds_cs;
        namespace noise_shader  = shaders::cloud_noise_cs;
        namespace shadow_shader = shaders::cloud_shadow_cs;

        WG_TWEAKABLE(bool, ARE_CLOUDS_ENABLED, true);

        // Also in `cloud_noise_cs.hlsl`.
        constexpr u32 SHAPE_SIZE  = 128;
        constexpr u32 DETAIL_SIZE = 32;
        constexpr u32 SHADOW_SIZE = 256;

        [[nodiscard]] constexpr Vec3u get_noise_groups(u32 size) noexcept {
            return Vec3u(size / 4, size / 4, size / 4);
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_cloud_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(ARE_CLOUDS_ENABLED);
    }
#endif

    CloudPass::~CloudPass() {
        m_shape.destroy(m_device);
        m_detail.destroy(m_device);
        m_shadow.destroy(m_device);
    }

    Status CloudPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(noise_shader::SHAPE_PASS, m_shape_pipeline));
        WG_TRY(pipelines.get(noise_shader::DETAIL_PASS, m_detail_pipeline));
        WG_TRY(pipelines.get(shadow_shader::SHADOW_PASS, m_shadow_pipeline));
        WG_TRY(pipelines.get(cloud_shader::MARCH_PASS, m_march));
        return pipelines.get(cloud_shader::BLEND_PASS, m_blend);
    }

    bool CloudPass::is_visible(const Environment& environment) noexcept {
        const CloudSettings& clouds = environment.clouds;
        return ARE_CLOUDS_ENABLED && environment.sky.mode != SkyMode::None && clouds.coverage > 0.0f
               && clouds.density > 0.0f && clouds.thickness > 0.0f;
    }

    Status CloudPass::create_textures() noexcept {
        const auto create = [&](PersistentTexture& texture, StringView name, const rhi::Extent3D& extent) {
            if (texture.texture) {
                return Status(StatusCode::Ok);
            }

            return texture.create(
                m_device,
                {
                    .name   = name,
                    .type   = extent.depth > 1 ? rhi::TextureType::Texture3D : rhi::TextureType::Texture2D,
                    .format = rhi::Format::R16Float,
                    .extent = extent,
                    .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
                }
            );
        };
        WG_TRY(create(m_shape, "cloud shapes", {.width = SHAPE_SIZE, .height = SHAPE_SIZE, .depth = SHAPE_SIZE}));
        WG_TRY(create(m_detail, "cloud details", {.width = DETAIL_SIZE, .height = DETAIL_SIZE, .depth = DETAIL_SIZE}));
        return create(m_shadow, "cloud shadow", {.width = SHADOW_SIZE, .height = SHADOW_SIZE});
    }

    void CloudPass::add_noise(const FrameBuild& frame) const noexcept {
        const auto add_step =
            [&](rdg::GraphName name, rhi::ComputePipelineHandle pipeline, rdg::TextureRef output, u32 size) {
                frame.graph.add_pass(
                    name,
                    [&](rdg::PassBuilder& pass) { pass.write(output, rhi::ShaderStage::Compute); },
                    [=](rdg::PassContext& context) {
                        const noise_shader::Set1 resources{.output = context.get_view(output)};
                        run_shader(context, pipeline, get_noise_groups(size), nullptr, resources);
                    }
                );
            };
        add_step("cloud shapes", m_shape_pipeline, m_shape.ref, SHAPE_SIZE);
        add_step("cloud details", m_detail_pipeline, m_detail.ref, DETAIL_SIZE);
    }

    Result<const PersistentTexture*> CloudPass::add_shadow(const FrameBuild& frame, const HazeInputs& haze) noexcept {
        const Environment& environment = frame.scene.get_environment();
        m_info                         = {};
        m_haze                         = haze.volume;
        if (!is_visible(environment)) {
            return nullptr;
        }

        WG_TRY(create_textures());
        const bool is_new = m_shape.is_new;
        m_shape.import(frame.graph, "cloud shapes");
        m_detail.import(frame.graph, "cloud details");
        m_shadow.import(frame.graph, "cloud shadow");
        if (is_new) {
            add_noise(frame);
        }

        const CloudSettings& clouds   = environment.clouds;
        const SkyLight&      light    = frame.scene.get_sky_light();
        const Textures&      textures = frame.system.textures;
        m_offset                      = frame.scene.move_clouds(frame.view.time);
        const auto range              = copy_to_frame(
            m_device,
            shaders::sky::CloudInfo{
                .sun_light         = light.sun_at_clouds,
                .coverage          = std::min(clouds.coverage, 1.0f),
                .ambient           = light.ambient_above,
                .density           = clouds.density,
                .haze_light        = haze.light,
                .haze_distance     = haze.distance,
                .offset            = m_offset,
                .base_height       = clouds.base_height,
                .thickness         = clouds.thickness,
                .weather_map       = textures.get_shader_index(clouds.weather_map, TextureUse::Mask)
                                     | (textures.get_sampler_index(TextureFilter::Linear, TextureWrap::Repeat) << 16),
                .weather_frequency = clouds.weather_map ? 1.0f / std::max(clouds.weather_size, 1.0f) : 0.0f,
                .step_count        = get_cloud_step_count(frame.system.live_settings.cloud_quality),
                .frame             = frame.system.frame,
            }
        );
        WG_TRY(range.status());
        m_info = range.value();
        frame.graph.add_pass(
            "cloud shadow",
            [&](rdg::PassBuilder& pass) {
                pass.read(m_shape.ref, rhi::ShaderStage::Compute);
                pass.read(m_detail.ref, rhi::ShaderStage::Compute);
                pass.write(m_shadow.ref, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [this, sampler = textures.get_linear_repeat(), common = frame.get_common_set()](rdg::PassContext& context) {
                const shadow_shader::Set2 resources{
                    .cloud_info   = m_info,
                    .shape_noise  = context.get_view(m_shape.ref),
                    .detail_noise = context.get_view(m_detail.ref),
                    .linear_wrap  = sampler,
                    .output       = context.get_view(m_shadow.ref),
                };
                run_shader(context, m_shadow_pipeline, {SHADOW_SIZE / 8, SHADOW_SIZE / 8, 1}, &common, resources);
            }
        );
        return &m_shadow;
    }

    CloudNoise CloudPass::get_noise() const noexcept {
        if (!m_info.buffer) {
            return {};
        }

        return {.info = m_info, .shape = m_shape.ref, .detail = m_detail.ref, .offset = m_offset};
    }

    Result<rdg::TextureRef>
    CloudPass::add(const FrameBuild& frame, const SkyTiles& tiles, ViewHistory& history) const noexcept {
        if (!m_info.buffer || !tiles.mask) {
            return rdg::TextureRef();
        }

        WG_TRY(history.import_clouds(frame.graph));
        const CloudImages     old     = history.get_old_clouds();
        const CloudImages     output  = history.get_new_clouds();
        const rhi::Extent3D   half    = get_half_extent(frame.extent);
        const rhi::Extent3D   quarter = get_half_extent(half);
        const rdg::TextureRef light =
            frame.graph.create_texture("new clouds", {.format = LIGHT_FORMAT, .extent = quarter});
        const rdg::TextureRef distance =
            frame.graph.create_texture("new cloud distance", {.format = rhi::Format::R16Float, .extent = quarter});

        // Visit the pixels of each block diagonally.
        constexpr Vec2u            OFFSETS[] = {{0, 0}, {1, 1}, {1, 0}, {0, 1}};
        const cloud_shader::Params params{
            .offset      = OFFSETS[frame.system.frame % 4],
            .size        = {static_cast<f32>(half.width), static_cast<f32>(half.height)},
            .has_history = old.light ? 1u : 0u,
        };
        const rdg::TextureRef empty    = frame.system.textures.get_black();
        const auto            add_step = [&](rdg::GraphName             name,
                                             rhi::ComputePipelineHandle pipeline,
                                             const CloudImages&         fresh,
                                             const CloudImages&         past,
                                             const CloudImages&         target,
                                             bool                       is_indirect) {
            const rdg::TextureRef inputs[] = {
                m_shape.ref,
                m_detail.ref,
                m_haze ? m_haze : frame.system.textures.get_empty_volume(),
                tiles.mask,
                fresh.light ? fresh.light : empty,
                fresh.distance ? fresh.distance : empty,
                past.light ? past.light : empty,
                past.distance ? past.distance : empty,
            };
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    for (const rdg::TextureRef texture : inputs) {
                        pass.read(texture, rhi::ShaderStage::Compute);
                    }

                    if (is_indirect) {
                        pass.read_indirect(tiles.arguments);
                    }

                    pass.write(target.light, rhi::ShaderStage::Compute);
                    pass.write(target.distance, rhi::ShaderStage::Compute);
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                },
                [=,
                 info      = m_info,
                 arguments = tiles.arguments,
                 repeat    = frame.system.textures.get_linear_repeat(),
                 clamp     = frame.system.textures.get_linear_clamp(),
                 common    = frame.get_common_set()](rdg::PassContext& context) {
                    const cloud_shader::Set2 resources{
                        .cloud_info      = info,
                        .shape_noise     = context.get_view(inputs[0]),
                        .detail_noise    = context.get_view(inputs[1]),
                        .linear_wrap     = repeat,
                        .linear_clamp    = clamp,
                        .haze            = context.get_view(inputs[2]),
                        .mask            = context.get_view(inputs[3]),
                        .new_light       = context.get_view(inputs[4]),
                        .new_distance    = context.get_view(inputs[5]),
                        .old_light       = context.get_view(inputs[6]),
                        .old_distance    = context.get_view(inputs[7]),
                        .output_light    = context.get_view(target.light),
                        .output_distance = context.get_view(target.distance),
                    };
                    if (is_indirect) {
                        run_shader_indirect(
                            context,
                            pipeline,
                            {.buffer = arguments, .offset = SkyTiles::CLOUD_ARGUMENTS},
                            &common,
                            resources,
                            params
                        );
                    } else {
                        run_image_shader(context, pipeline, half, &common, resources, params);
                    }
                }
            );
        };
        const CloudImages fresh{.light = light, .distance = distance};
        add_step("clouds", m_march, {}, {}, fresh, true);

        // Without any sky, it marks the whole history as empty.
        add_step("blend clouds", m_blend, fresh, old, output, false);
        return output.light;
    }

} // namespace wmoge::render::detail
