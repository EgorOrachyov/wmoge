// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "sky_cubemap_pass_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/sky_cubemap_cs.generated.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace cubemap_shader = shaders::sky_cubemap_cs;

        WG_TWEAKABLE(bool, IS_SKY_REFLECTED, true);

        constexpr f32 MIN_LIGHT_CHANGE = 0.01f;  ///< Part of the light.
        constexpr f32 MIN_SUN_CHANGE   = 0.002f; ///< Radians, a tenth of a pixel.
        constexpr f32 MIN_CLOUD_CHANGE = 0.02f;  ///< Way of the clouds, compared with their height.
        constexpr f32 MIN_RISE         = 0.01f;  ///< Kilometers that the camera rises or falls.
        constexpr u32 FACE_COUNT       = 6;

        [[nodiscard]] bool is_other_light(const Vec3& old, const Vec3& now) noexcept {
            const Vec3 change = now - old;
            const f32  size   = std::max({now.x, now.y, now.z, old.x, old.y, old.z});
            return math::dot(change, change) > size * size * (MIN_LIGHT_CHANGE * MIN_LIGHT_CHANGE);
        }

        [[nodiscard]] constexpr Vec3u get_groups(u32 size) noexcept {
            return {(size + 7) / 8, (size + 7) / 8, FACE_COUNT};
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_sky_cubemap_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(IS_SKY_REFLECTED);
    }
#endif

    SkyCubemapPass::~SkyCubemapPass() {
        m_sharp.destroy(m_device);
        for (Cubemap& cubemap : m_cubemaps) {
            cubemap.texture.destroy(m_device);
        }
    }

    Status SkyCubemapPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(cubemap_shader::DRAW_PASS, m_draw));
        return pipelines.get(cubemap_shader::BLUR_PASS, m_blur);
    }

    bool SkyCubemapPass::is_visible(const Environment& environment) noexcept {
        return IS_SKY_REFLECTED && SkyPass::is_visible(environment);
    }

    bool SkyCubemapPass::has_changed(const Contents& old, const Contents& now) noexcept {
        if (old.sky != now.sky || old.texture != now.texture || old.has_clouds != now.has_clouds
            || is_other_light(old.ground, now.ground) || is_other_light(old.sun_light, now.sun_light)) {
            return true;
        }

        const Vec3 turn     = now.sun_direction - old.sun_direction;
        const bool has_turn = math::dot(turn, turn) > MIN_SUN_CHANGE * MIN_SUN_CHANGE;
        if (now.is_atmosphere && (has_turn || std::abs(now.altitude - old.altitude) > MIN_RISE)) {
            return true;
        }

        const Vec2 way      = now.cloud_place - old.cloud_place;
        const f32  distance = std::max(now.clouds.base_height, 100.0f) * MIN_CLOUD_CHANGE;
        return now.has_clouds
               && (has_turn || old.clouds != now.clouds || old.weather_map != now.weather_map
                   || is_other_light(old.ambient, now.ambient) || way.x * way.x + way.y * way.y > distance * distance);
    }

    Status SkyCubemapPass::create_textures() noexcept {
        const auto create = [&](PersistentTexture& texture, StringView name, u32 mip_count) {
            return texture.create(
                m_device,
                {
                    .name        = name,
                    .type        = rhi::TextureType::Cube,
                    .format      = LIGHT_FORMAT,
                    .extent      = {.width = SIZE, .height = SIZE},
                    .mip_count   = mip_count,
                    .layer_count = FACE_COUNT,
                    .usage       = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
                }
            );
        };
        if (!m_sharp.texture) {
            WG_TRY(create(m_sharp, "sharp sky", 1));
        }

        for (Cubemap& cubemap : m_cubemaps) {
            if (!cubemap.texture.texture) {
                WG_TRY(create(cubemap.texture, "reflected sky", MIP_COUNT));
            }

            for (u32 mip = 0; mip < MIP_COUNT; ++mip) {
                if (!cubemap.mips[mip]) {
                    const auto view = m_device.create_view({
                        .name    = "reflected sky",
                        .texture = cubemap.texture.texture,
                        .range   = {.base_mip = mip, .mip_count = 1},
                    });
                    WG_TRY(view.status());
                    cubemap.mips[mip] = view.value();
                }
            }
        }

        return StatusCode::Ok;
    }

    void SkyCubemapPass::draw(const FrameBuild& frame, const SkyPass& sky, const CloudPass& clouds) const noexcept {
        const Textures&       textures = frame.system.textures;
        const SkyTables       tables   = m_contents.is_atmosphere ? sky.add_view(frame) : SkyTables();
        const CloudNoise      noise    = clouds.get_noise();
        const rdg::TextureRef images[] = {
            tables.transmittance ? tables.transmittance : textures.get_black(),
            tables.scattering ? tables.scattering : textures.get_black(),
            tables.view ? tables.view : textures.get_black(),
            noise.shape ? noise.shape : textures.get_empty_volume(),
            noise.detail ? noise.detail : textures.get_empty_volume(),
            textures.get_empty_cubemap(),
        };
        const SkySettings& settings = m_contents.sky;
        const Vec3         color    = Vec3(settings.color.r, settings.color.g, settings.color.b) * settings.intensity;
        const cubemap_shader::Params params{
            .color      = m_contents.is_atmosphere ? m_contents.sun_light : color,
            .mode       = static_cast<u32>(settings.mode),
            .ground     = m_contents.ground,
            .size       = SIZE,
            .texture    = m_contents.texture,
            .has_clouds = m_contents.has_clouds ? 1u : 0u,
        };
        frame.graph.add_pass(
            "draw reflected sky",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef image : images) {
                    pass.read(image, rhi::ShaderStage::Compute);
                }

                pass.write(m_sharp.ref, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_draw,
             output   = m_sharp.ref,
             unused   = frame.view.no_info,
             repeat   = textures.get_linear_repeat(),
             clamp    = textures.get_linear_clamp(),
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const cubemap_shader::Set2 resources{
                    .air                 = tables.air.buffer ? tables.air : unused,
                    .transmittance_table = context.get_view(images[0]),
                    .scattering_table    = context.get_view(images[1]),
                    .sky_view            = context.get_view(images[2]),
                    .cloud_info          = noise.info.buffer ? noise.info : unused,
                    .shape_noise         = context.get_view(images[3]),
                    .detail_noise        = context.get_view(images[4]),
                    .sharp               = context.get_view(images[5]),
                    .linear_wrap         = repeat,
                    .linear_clamp        = clamp,
                    .output              = context.get_view(output),
                };
                run_shader(context, pipeline, get_groups(SIZE), &common, resources, params);
            }
        );
    }

    void SkyCubemapPass::blur(const FrameBuild& frame, const Cubemap& target, u32 mip) const noexcept {
        const Textures&       textures = frame.system.textures;
        const rdg::TextureRef black    = textures.get_black();
        const rdg::TextureRef volume   = textures.get_empty_volume();
        frame.graph.add_pass(
            "blur reflected sky",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef image : {m_sharp.ref, black, volume}) {
                    pass.read(image, rhi::ShaderStage::Compute);
                }

                pass.write(target.texture.ref, rhi::ShaderStage::Compute, {.base_mip = mip, .mip_count = 1});
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_blur,
             sharp    = m_sharp.ref,
             output   = target.mips[mip],
             unused   = frame.view.no_info,
             repeat   = textures.get_linear_repeat(),
             clamp    = textures.get_linear_clamp(),
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const rhi::TextureViewHandle no_image = context.get_view(black);
                const rhi::TextureViewHandle no_noise = context.get_view(volume);
                const cubemap_shader::Set2   resources{
                    .air                 = unused,
                    .transmittance_table = no_image,
                    .scattering_table    = no_image,
                    .sky_view            = no_image,
                    .cloud_info          = unused,
                    .shape_noise         = no_noise,
                    .detail_noise        = no_noise,
                    .sharp               = context.get_view(sharp),
                    .linear_wrap         = repeat,
                    .linear_clamp        = clamp,
                    .output              = output,
                };
                const cubemap_shader::Params params{
                    .size      = SIZE >> mip,
                    .roughness = static_cast<f32>(mip) / static_cast<f32>(MIP_COUNT - 1),
                };
                run_shader(context, pipeline, get_groups(SIZE >> mip), &common, resources, params);
            }
        );
    }

    Result<const PersistentTexture*>
    SkyCubemapPass::add(const FrameBuild& frame, const SkyPass& sky, const CloudPass& clouds, bool is_cut) noexcept {
        const Environment& environment = frame.scene.get_environment();
        if (!is_visible(environment)) {
            m_is_empty = true; // What it shows is old when the sky returns.
            return nullptr;
        }

        WG_TRY(create_textures());
        m_sharp.import(frame.graph, "sharp sky");
        for (Cubemap& cubemap : m_cubemaps) {
            cubemap.texture.import(frame.graph, "reflected sky");
        }

        const SkyLight&  light    = frame.scene.get_sky_light();
        const Textures&  textures = frame.system.textures;
        const Vec3&      position = frame.view.position;
        const CloudNoise noise    = clouds.get_noise();
        const Contents   now{
            .sky           = environment.sky,
            .clouds        = environment.clouds,
            .sun_direction = frame.view.gpu.sun_direction,
            .sun_light     = light.sun_above,
            .ambient       = light.ambient_above,
            .ground        = light.ambient_below,
            .cloud_place   = Vec2(position.x, position.z) + noise.offset,
            .altitude      = get_camera_altitude(frame.view),
            .texture       = textures.get_shader_index(environment.sky.texture, TextureUse::Hdr)
                             | (textures.get_sampler_index(TextureFilter::Linear, TextureWrap::Repeat) << 16),
            .weather_map   = textures.get_shader_index(environment.clouds.weather_map, TextureUse::Mask),
            .is_atmosphere = environment.sky.mode == SkyMode::Atmosphere,
            .has_clouds    = bool(noise.info.buffer),
        };
        const bool is_other_sky = m_is_empty || m_contents.sky.mode != now.sky.mode;
        const bool is_urgent    = is_cut || is_other_sky;
        const bool is_finished  = m_next_mip == MIP_COUNT;
        if (is_other_sky || ((is_finished || is_cut) && has_changed(m_contents, now))) {
            m_contents = now;
            m_next_mip = 0;
            draw(frame, sky, clouds);
        }

        // The sharp mip is only a copy and needs no frame of its own.
        const u32 hidden = 1 - m_visible;
        while (m_next_mip < MIP_COUNT) {
            const u32 mip = m_next_mip++;
            blur(frame, m_cubemaps[hidden], mip);
            if (m_next_mip == MIP_COUNT) {
                m_visible  = hidden;
                m_is_empty = false;
            }

            if (mip > 0 && !is_urgent) {
                break;
            }
        }

        return &m_cubemaps[m_visible].texture;
    }

} // namespace wmoge::render::detail
