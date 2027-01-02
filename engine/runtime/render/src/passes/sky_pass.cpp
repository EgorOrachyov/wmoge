// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "sky_pass_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/haze_cs.generated.hpp>
#include <wmoge/engine/shaders/sky_cs.generated.hpp>
#include <wmoge/engine/shaders/sky_tables_cs.generated.hpp>
#include <wmoge/engine/shaders/sky_tiles_cs.generated.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        namespace haze_shader  = shaders::haze_cs;
        namespace sky_shader   = shaders::sky_cs;
        namespace table_shader = shaders::sky_tables_cs;
        namespace tile_shader  = shaders::sky_tiles_cs;

        WG_TWEAKABLE(bool, IS_SKY_ENABLED, true);
        WG_TWEAKABLE(bool, IS_HAZE_ENABLED, true);

        // Also in `sky.hlsl`, `haze_cs.hlsl` and `sky_tiles.hlsl`.
        constexpr rhi::Extent3D TRANSMITTANCE_SIZE{.width = 256, .height = 64};
        constexpr rhi::Extent3D SCATTERING_SIZE{.width = 32, .height = 32};
        constexpr rhi::Extent3D VIEW_SIZE{.width = 192, .height = 108};
        constexpr u32           HAZE_SIZE     = 32;
        constexpr f32           HAZE_DISTANCE = 50'000.0f; ///< Meters.
        constexpr u32           TILE_SIZE     = 16;

        [[nodiscard]] constexpr Vec3u get_groups(const rhi::Extent3D& extent) noexcept {
            return {(extent.width + 7) / 8, (extent.height + 7) / 8, 1};
        }

        [[nodiscard]] bool has_atmosphere(const FrameBuild& frame) noexcept {
            return IS_SKY_ENABLED && frame.scene.get_environment().sky.mode == SkyMode::Atmosphere;
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_sky_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(IS_SKY_ENABLED);
        panel.tweakable(IS_HAZE_ENABLED);
    }
#endif

    SkyPass::~SkyPass() {
        m_transmittance.destroy(m_device);
        m_scattering.destroy(m_device);
    }

    Status SkyPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(table_shader::TRANSMITTANCE_PASS, m_transmittance_pipeline));
        WG_TRY(pipelines.get(table_shader::SCATTERING_PASS, m_scattering_pipeline));
        WG_TRY(pipelines.get(table_shader::VIEW_PASS, m_view_pipeline));
        WG_TRY(pipelines.get(haze_shader::HAZE_PASS, m_haze));
        WG_TRY(pipelines.get(tile_shader::CLEAR_PASS, m_clear));
        WG_TRY(pipelines.get(tile_shader::FIND_PASS, m_find));
        return pipelines.get(sky_shader::SKY_PASS, m_sky);
    }

    void SkyPass::add_table(
        const FrameBuild&          frame,
        rdg::GraphName             name,
        rhi::ComputePipelineHandle pipeline,
        rdg::TextureRef            output,
        const Vec3u&               groups,
        rdg::BufferRef             arguments
    ) const noexcept {
        // The tables that do not exist yet are not read.
        const rdg::TextureRef empty         = frame.system.textures.get_black();
        const rdg::TextureRef transmittance = output != m_transmittance.ref ? m_transmittance.ref : empty;
        const bool            is_view       = pipeline == m_view_pipeline;
        const rdg::TextureRef scattering    = is_view ? m_scattering.ref : empty;
        frame.graph.add_pass(
            name,
            [&](rdg::PassBuilder& pass) {
                pass.read(transmittance, rhi::ShaderStage::Compute);
                pass.read(scattering, rhi::ShaderStage::Compute);
                pass.write(output, rhi::ShaderStage::Compute);
                if (arguments) {
                    pass.read_indirect(arguments);
                }
            },
            [=,
             air     = m_air_range,
             sampler = frame.system.textures.get_linear_clamp(),
             params  = table_shader::Params{
                 .to_sun   = frame.view.gpu.sun_direction,
                 .altitude = get_camera_altitude(frame.view),
             }](rdg::PassContext& context) {
                const table_shader::Set1 resources{
                    .air                 = air,
                    .transmittance_table = context.get_view(transmittance),
                    .scattering_table    = context.get_view(scattering),
                    .linear_clamp        = sampler,
                    .output              = context.get_view(output),
                };
                if (arguments) {
                    run_shader_indirect(
                        context,
                        pipeline,
                        {.buffer = arguments, .offset = SkyTiles::VIEW_ARGUMENTS},
                        nullptr,
                        resources,
                        params
                    );
                } else {
                    run_shader(context, pipeline, groups, nullptr, resources, params);
                }
            }
        );
    }

    Status SkyPass::update_tables(const FrameBuild& frame) noexcept {
        const shaders::sky::AirInfo air   = make_air_info(frame.scene.get_environment().sky);
        const auto                  range = copy_to_frame(frame.system.device, air);
        WG_TRY(range.status());
        m_air_range = range.value();
        if (!m_scattering.texture) {
            const auto create = [&](PersistentTexture& texture, StringView name, const rhi::Extent3D& extent) {
                return texture.texture ? Status(StatusCode::Ok)
                                       : texture.create(
                                             m_device,
                                             {
                                                 .name   = name,
                                                 .format = LIGHT_FORMAT,
                                                 .extent = extent,
                                                 .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
                                             }
                                         );
            };
            WG_TRY(create(m_transmittance, "sky transmittance", TRANSMITTANCE_SIZE));
            WG_TRY(create(m_scattering, "sky scattering", SCATTERING_SIZE));
        }

        const bool has_changed = m_scattering.is_new || std::memcmp(&air, &m_air, sizeof(air)) != 0;
        m_transmittance.import(frame.graph, "sky transmittance");
        m_scattering.import(frame.graph, "sky scattering");
        if (has_changed) {
            m_air = air;
            add_table(
                frame,
                "sky transmittance",
                m_transmittance_pipeline,
                m_transmittance.ref,
                get_groups(TRANSMITTANCE_SIZE)
            );
            add_table(frame, "sky scattering", m_scattering_pipeline, m_scattering.ref, get_groups(SCATTERING_SIZE));
        }

        return StatusCode::Ok;
    }

    Result<HazeInputs> SkyPass::add_haze(const FrameBuild& frame) noexcept {
        if (!has_atmosphere(frame)) {
            return HazeInputs{};
        }

        WG_TRY(update_tables(frame));
        if (!IS_HAZE_ENABLED) {
            return HazeInputs{};
        }

        const rdg::TextureRef output = frame.graph.create_texture(
            "haze",
            {
                .type   = rhi::TextureType::Texture3D,
                .format = LIGHT_FORMAT,
                .extent = {.width = HAZE_SIZE, .height = HAZE_SIZE, .depth = HAZE_SIZE},
            }
        );
        frame.graph.add_pass(
            "haze",
            [&](rdg::PassBuilder& pass) {
                pass.read(m_transmittance.ref, rhi::ShaderStage::Compute);
                pass.read(m_scattering.ref, rhi::ShaderStage::Compute);
                pass.write(output, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             this,
             pipeline = m_haze,
             sampler  = frame.system.textures.get_linear_clamp(),
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const haze_shader::Set2 resources{
                    .air                 = m_air_range,
                    .transmittance_table = context.get_view(m_transmittance.ref),
                    .scattering_table    = context.get_view(m_scattering.ref),
                    .linear_clamp        = sampler,
                    .output              = context.get_view(output),
                };
                run_shader(
                    context,
                    pipeline,
                    {HAZE_SIZE / 8, HAZE_SIZE / 8, 1},
                    &common,
                    resources,
                    haze_shader::Params{.distance = HAZE_DISTANCE * 0.001f}
                );
            }
        );
        return HazeInputs{
            .volume   = output,
            .light    = frame.scene.get_sky_light().sun_above,
            .distance = HAZE_DISTANCE,
        };
    }

    bool SkyPass::is_visible(const Environment& environment) noexcept {
        return IS_SKY_ENABLED && environment.sky.mode != SkyMode::None;
    }

    SkyTables SkyPass::add_view(const FrameBuild& frame) const noexcept {
        const rdg::TextureRef view =
            frame.graph.create_texture("whole sky", {.format = LIGHT_FORMAT, .extent = VIEW_SIZE});
        add_table(frame, "whole sky", m_view_pipeline, view, get_groups(VIEW_SIZE), {});
        return {
            .air           = m_air_range,
            .transmittance = m_transmittance.ref,
            .scattering    = m_scattering.ref,
            .view          = view,
        };
    }

    SkyTiles SkyPass::find_sky(const FrameBuild& frame, rdg::TextureRef depth) const noexcept {
        if (!is_visible(frame.scene.get_environment())) {
            return {};
        }

        const rhi::Extent3D size{
            .width  = (frame.extent.width + TILE_SIZE - 1) / TILE_SIZE,
            .height = (frame.extent.height + TILE_SIZE - 1) / TILE_SIZE,
        };
        const SkyTiles result{
            .mask      = frame.graph.create_texture("sky mask", {.format = rhi::Format::R16Float, .extent = size}),
            .tiles     = frame.graph.create_buffer("sky tiles", {.size = u64{size.width} * size.height * sizeof(u32)}),
            .arguments = frame.graph.create_buffer("sky arguments", {.size = 3 * sizeof(rhi::DispatchArguments)}),
        };
        const auto add_step = [&](rdg::GraphName name, rhi::ComputePipelineHandle pipeline, const Vec3u& groups) {
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    pass.read(depth, rhi::ShaderStage::Compute);
                    pass.write(result.mask, rhi::ShaderStage::Compute);
                    pass.write(result.tiles, rhi::ShaderStage::Compute);
                    pass.write(result.arguments, rhi::ShaderStage::Compute);
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                },
                [=,
                 sampler = frame.system.textures.get_linear_clamp(),
                 common  = frame.get_common_set()](rdg::PassContext& context) {
                    const tile_shader::Set2 resources{
                        .depth        = context.get_view(depth),
                        .linear_clamp = sampler,
                        .mask         = context.get_view(result.mask),
                        .tiles        = {.buffer = context.get_buffer(result.tiles)},
                        .arguments    = {.buffer = context.get_buffer(result.arguments)},
                    };
                    run_shader(context, pipeline, groups, &common, resources);
                }
            );
        };
        add_step("clear sky tiles", m_clear, {1, 1, 1});
        add_step("find sky", m_find, get_groups(size));
        return result;
    }

    Status SkyPass::add(
        const FrameBuild& frame,
        const SkyTiles&   tiles,
        rdg::TextureRef   depth,
        rdg::TextureRef   clouds,
        rdg::TextureRef   light
    ) noexcept {
        if (!tiles.mask) {
            return StatusCode::Ok;
        }

        const SkySettings&    sky           = frame.scene.get_environment().sky;
        const Textures&       textures      = frame.system.textures;
        const bool            is_atmosphere = has_atmosphere(frame);
        const rdg::TextureRef empty         = textures.get_black();
        rdg::TextureRef       sky_view      = empty;
        if (is_atmosphere) {
            sky_view = frame.graph.create_texture("sky view", {.format = LIGHT_FORMAT, .extent = VIEW_SIZE});
            add_table(frame, "sky view", m_view_pipeline, sky_view, {}, tiles.arguments);
        }

        const auto get_index = [&](Handle<Texture> texture, TextureUse use, TextureWrap wrap) {
            return textures.get_shader_index(texture, use)
                   | (textures.get_sampler_index(TextureFilter::Linear, wrap) << 16);
        };
        const sky_shader::SkyInfo info{
            .color           = Vec3(sky.color.r, sky.color.g, sky.color.b) * sky.intensity,
            .mode            = static_cast<u32>(sky.mode),
            .sun_illuminance = frame.scene.get_sky_light().sun_above,
            .sun_radius      = std::max(sky.sun_size * 0.5f, 1e-4f),
            .star_rotation   = {sky.star_rotation.x, sky.star_rotation.y, sky.star_rotation.z, sky.star_rotation.w},
            .star_intensity  = sky.star_intensity,
            .texture         = get_index(sky.texture, TextureUse::Hdr, TextureWrap::Repeat),
            .sun_texture     = get_index(sky.sun_texture, TextureUse::Color, TextureWrap::Clamp),
            .stars           = get_index(sky.stars, TextureUse::Color, TextureWrap::Repeat),
            .has_sun_texture = sky.sun_texture ? 1u : 0u,
            .has_stars       = sky.stars ? 1u : 0u,
            .has_clouds      = clouds ? 1u : 0u,
        };
        const auto info_range = copy_to_frame(m_device, info);
        WG_TRY(info_range.status());
        const shader::BufferRange sky_info      = info_range.value();
        const rdg::TextureRef     transmittance = is_atmosphere ? m_transmittance.ref : empty;
        const rdg::TextureRef     scattering    = is_atmosphere ? m_scattering.ref : empty;
        const rdg::TextureRef     cloud_image   = clouds ? clouds : empty;
        frame.graph.add_pass(
            "sky",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {transmittance, scattering, sky_view, cloud_image, depth}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.read(tiles.tiles, rhi::ShaderStage::Compute);
                pass.read_indirect(tiles.arguments);
                pass.write(light, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_sky,
             air      = is_atmosphere ? m_air_range : sky_info,
             sampler  = textures.get_linear_clamp(),
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const sky_shader::Set2 resources{
                    .sky                 = sky_info,
                    .air                 = air,
                    .transmittance_table = context.get_view(transmittance),
                    .scattering_table    = context.get_view(scattering),
                    .sky_view            = context.get_view(sky_view),
                    .clouds              = context.get_view(cloud_image),
                    .linear_clamp        = sampler,
                    .depth               = context.get_view(depth),
                    .tiles               = {.buffer = context.get_buffer(tiles.tiles)},
                    .output              = context.get_view(light),
                };
                run_shader_indirect(
                    context,
                    pipeline,
                    {.buffer = tiles.arguments, .offset = SkyTiles::SKY_ARGUMENTS},
                    &common,
                    resources
                );
            }
        );
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
