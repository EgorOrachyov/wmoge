// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "renderer_deferred_internal.hpp"

#include "../debug/scene_shapes_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/tweakable.hpp>

#include <algorithm>
#include <cmath>

namespace wmoge::render {

    using namespace detail;

    namespace {

        WG_TWEAKABLE(f32, TAA_MIP_BIAS, -0.5f, -2.0f, 0.0f);
        WG_TWEAKABLE(f32, UPSCALER_MIP_BIAS, -1.0f, -2.0f, 0.0f); ///< Added to the difference between both sizes.

        constexpr f32 MAX_RENDER_SCALE = 2.0f;

        [[nodiscard]] rhi::Extent3D get_render_extent(const rhi::Extent3D& output, f32 scale) noexcept {
            const auto get_size = [&](u32 size) {
                return std::max(static_cast<u32>(std::lround(static_cast<f32>(size) * scale)), 1u);
            };
            return {.width = get_size(output.width), .height = get_size(output.height)};
        }

#if WG_ENABLE_NON_RETAIL
        void set_debug_textures(DebugState& debug, Span<const DebugTexture> textures) noexcept {
            debug.textures.clear();
            for (const DebugTexture& texture : textures) {
                if (texture.texture) {
                    debug.textures.push_back(texture);
                }
            }
        }
#endif

    } // namespace

    Result<Renderer*> create_renderer_deferred(RenderSystem& system, Allocator& allocator, const RendererDesc& desc) {
        return make_renderer<RendererDeferred>(system, allocator, desc);
    }

    RendererDeferred::RendererDeferred([[maybe_unused]] Allocator& allocator, RenderSystemState& system) noexcept
        : m_system(system),
          m_history(system.device),
          m_view_cells(system),
          m_shadows(system),
          m_visibility(system),
          m_decals(system),
          m_fake_lights(system),
          m_sky(system.device),
          m_clouds(system.device),
          m_sky_cubemap(system.device),
          m_upscaler(system),
          m_flares(system),
          m_tonemap(system.device)
#if WG_ENABLE_NON_RETAIL
          ,
          m_debug_draw(system)
#endif
    {
    }

    RendererDeferred::~RendererDeferred() = default;

    Status RendererDeferred::initialize(const RenderTarget& target) noexcept {
        PipelineCache& pipelines = m_system.pipeline_cache;
        WG_TRY(m_history.initialize());
        WG_TRY(m_view_cells.initialize());
        WG_TRY(m_shadows.initialize());
        WG_TRY(m_visibility.initialize());
        WG_TRY(m_decals.initialize());
        WG_TRY(m_fake_lights.initialize());
        WG_TRY(m_occlusion.initialize(pipelines));
        WG_TRY(m_lighting.initialize(pipelines));
        WG_TRY(m_reflections.initialize(pipelines));
        WG_TRY(m_sky.initialize(pipelines));
        WG_TRY(m_clouds.initialize(pipelines));
        WG_TRY(m_sky_cubemap.initialize(pipelines));
        WG_TRY(m_fog.initialize(pipelines));
        WG_TRY(m_taa.initialize(pipelines));
        WG_TRY(m_upscaler.initialize());
        WG_TRY(m_depth_of_field.initialize(pipelines));
        WG_TRY(m_motion_blur.initialize(pipelines));
        WG_TRY(m_exposure.initialize(pipelines));
        WG_TRY(m_bloom.initialize(pipelines));
        WG_TRY(m_flares.initialize());
        WG_TRY(m_tonemap.initialize(pipelines));
#if WG_ENABLE_NON_RETAIL
        WG_TRY(m_debug_view.initialize(pipelines));
#endif
        return set_target(target);
    }

    Status RendererDeferred::set_target(const RenderTarget& target) noexcept {
        WG_VERIFY(target.width > 0 && target.height > 0, "Skip rendering while the target has no size");
        if (target.format != m_target.format) {
            WG_TRY(m_copy.set_format(m_system.pipeline_cache, target.format));
#if WG_ENABLE_NON_RETAIL
            WG_TRY(m_debug_draw.set_format(target.format));
#endif
        }

        if (target != m_target) {
            m_history.drop();
        }

        m_target = target;
        return StatusCode::Ok;
    }

    Status RendererDeferred::render(const RenderContext& context) noexcept {
        WG_PROFILE_SCOPE("RendererDeferred::render");
        if (context.camera_cut) {
            m_history.drop();
        }

        const PostProcessSettings* post_process = &context.post_process;
        ColorTableBlend            table_blend  = context.color_table_blend;
#if WG_ENABLE_NON_RETAIL
        if (m_system.debug.overrides_image) {
            post_process = &m_system.debug.image;
            table_blend  = {};
        }
#endif

        const rhi::Extent3D output_extent{.width = m_target.width, .height = m_target.height};
        const AntiAliasing  anti_aliasing = m_system.live_settings.anti_aliasing;
        const bool          uses_upscaler = anti_aliasing == AntiAliasing::Fsr && m_upscaler.exists();
        const bool          uses_history  = anti_aliasing != AntiAliasing::None;
        const f32 scale = std::min(m_system.live_settings.render_scale, uses_upscaler ? 1.0f : MAX_RENDER_SCALE);
        const rhi::Extent3D extent = get_render_extent(output_extent, scale);
        const Jitter        jitter = uses_history ? get_jitter(m_system.frame, uses_upscaler ? scale : 1.0f) : Jitter();
        f32                 mip_bias = uses_history ? TAA_MIP_BIAS : 0.0f;
        if (uses_upscaler) {
            mip_bias = std::log2(scale) + UPSCALER_MIP_BIAS;
        }

        m_history.set_extent(extent);
        const bool is_cut = !m_history.is_valid;
        ViewState  view;
        WG_TRY(make_view(
            m_system,
            context,
            post_process->exposure,
            {
                .extent                    = extent,
                .jitter                    = jitter.offset,
                .mip_bias                  = mip_bias,
                .allows_automatic_exposure = true,
                .has_cloud_shadow          = CloudPass::is_visible(context.scene.get_state().get_environment()),
                .has_sky_cubemap           = SkyCubemapPass::is_visible(context.scene.get_state().get_environment()),
            },
            m_history,
            view
        ));
        FrameBuild frame{
            .graph         = context.graph,
            .system        = m_system,
            .scene         = context.scene.get_state(),
            .view          = view,
            .extent        = extent,
            .output_extent = output_extent,
            .lights        = {},
            .indirect      = {},
            .fog           = {},
        };

        // Visibility
        VisibilityResult visible;
        m_view_cells.select_lights(frame);
        WG_TRY(m_shadows.prepare(frame, m_view_cells.get_lights(), is_cut));
        WG_TRY(m_visibility.add(frame, is_cut, m_shadows.get_views(), visible));

        // Surfaces
        const GBuffer gbuffer = m_gbuffer.add(frame, visible.opaque, visible.depth);
        WG_TRY(m_decals.add(frame, gbuffer));
        WG_TRY(m_fake_lights.add(frame, gbuffer));

        // Light
        WG_TRY(m_shadows.add(frame, visible));
        const auto cells = m_view_cells.add(frame, m_shadows, uses_history);
        WG_TRY(cells.status());
        frame.lights   = cells.value().lights;
        frame.indirect = cells.value().indirect;

        const auto haze = m_sky.add_haze(frame);
        WG_TRY(haze.status());
        const auto cloud_shadow = m_clouds.add_shadow(frame, haze.value());
        WG_TRY(cloud_shadow.status());
        if (cloud_shadow.value() != nullptr) {
            frame.lights.cloud_shadow = *cloud_shadow.value();
        }

        const auto sky_cubemap = m_sky_cubemap.add(frame, m_sky, m_clouds, is_cut);
        WG_TRY(sky_cubemap.status());
        if (sky_cubemap.value() != nullptr) {
            frame.lights.sky_cubemap = *sky_cubemap.value();
        }

        const rdg::TextureRef occlusion =
            m_occlusion.add(frame, gbuffer, post_process->ambient_occlusion, uses_history);
        const bool uses_image = ReflectionsPass::uses_image(m_system.live_settings, post_process->reflections);
        const ReflectionsPass::Inputs surfaces{
            .light     = m_lighting.add(frame, gbuffer, occlusion),
            .occlusion = occlusion,
            .pyramid   = uses_image ? m_visibility.get_pyramid(frame, gbuffer.depth) : rdg::TextureRef(),
        };
        const auto reflections =
            m_reflections.add(frame, gbuffer, surfaces, post_process->reflections, uses_history, m_history);
        WG_TRY(reflections.status());

        // Air
        const SkyTiles sky    = m_sky.find_sky(frame, gbuffer.depth);
        const auto     clouds = m_clouds.add(frame, sky, m_history);
        WG_TRY(clouds.status());
        WG_TRY(m_sky.add(frame, sky, gbuffer.depth, clouds.value(), reflections.value().light));
        const auto fog = m_fog.add(frame, cells.value().fog, haze.value(), m_history);
        WG_TRY(fog.status());
        frame.fog                         = fog.value();
        const rdg::TextureRef light       = m_fog.apply(frame, gbuffer.depth, reflections.value().light);
        const ViewDraws       transparent = m_visibility.hide_transparent(frame, visible.transparent, gbuffer.depth);
        const rdg::TextureRef reactive    = add_transparent_pass(frame, transparent, gbuffer.depth, light);

        // Image
        rdg::TextureRef       image        = light;
        rhi::Extent3D         image_extent = extent;
        const TaaPass::Inputs smoothing{
            .light    = light,
            .depth    = gbuffer.depth,
            .motion   = gbuffer.motion,
            .reactive = reactive,
        };
        if (uses_upscaler) {
            const auto upscaled = m_upscaler.add(frame, smoothing, jitter, is_cut);
            WG_TRY(upscaled.status());
            image        = upscaled.value();
            image_extent = output_extent;
        } else {
            m_upscaler.skip();
            if (uses_history) {
                WG_TRY(m_history.import_images(frame.graph));
                image = m_taa.add(frame, smoothing, m_history);
            }
        }

        const rdg::TextureRef          smooth = image;
        const DepthOfFieldPass::Result focus =
            m_depth_of_field.add(frame, image, image_extent, gbuffer.depth, post_process->depth_of_field);
        const MotionBlurPass::Result motion = m_motion_blur.add(
            frame,
            {
                .image      = focus.image,
                .extent     = image_extent,
                .depth      = gbuffer.depth,
                .motion     = gbuffer.motion,
                .delta_time = is_cut ? 0.0f : context.time.delta,
            },
            post_process->motion_blur
        );
        image = motion.image;

        ExposureResult exposure;
        WG_TRY(m_exposure.add(
            frame,
            image,
            image_extent,
            post_process->exposure,
            m_history,
            context.time.delta,
            is_cut,
            exposure
        ));
        const rdg::TextureRef bloom  = m_bloom.add(frame, image, image_extent, post_process->bloom);
        const auto            flares = m_flares.add(
            frame,
            gbuffer,
            {.light = smooth, .delta_time = context.time.delta, .is_cut = is_cut},
            post_process->sparkles
        );
        WG_TRY(flares.status());
        m_screen_effects.select(m_system, context.screen_effects);
        WG_TRY(m_screen_effects.add(
            frame,
            ScreenEffectPoint::BeforeToneMapping,
            {.extent = image_extent, .depth = gbuffer.depth, .normal = gbuffer.normal},
            image
        ));
        rdg::TextureRef color =
            m_tonemap.add(frame, image, bloom, flares.value(), exposure, *post_process, table_blend);
        WG_TRY(m_screen_effects.add(
            frame,
            ScreenEffectPoint::AfterToneMapping,
            {.extent = output_extent, .depth = gbuffer.depth, .normal = gbuffer.normal},
            color
        ));
#if WG_ENABLE_NON_RETAIL
        const DebugTexture textures[] = {
            {.name = "light", .texture = light},
            {.name = "color", .texture = color},
            {.name = "shadow atlas", .texture = frame.lights.atlas.ref},
            {.name = "shadow cascades", .texture = frame.lights.cascades.ref},
            {.name = "gbuffer light", .texture = gbuffer.light},
            {.name = "gbuffer motion", .texture = gbuffer.motion},
            {.name = "depth", .texture = gbuffer.depth},
            {.name = "clouds", .texture = clouds.value()},
            {.name = "cloud shadow", .texture = frame.lights.cloud_shadow.ref},
            {.name = "occluders", .texture = m_visibility.get_occluders(), .mip_count = DepthPyramidPass::MIP_COUNT},
            {.name = "ambient occlusion", .texture = occlusion},
            {.name = "reflections", .texture = reflections.value().image},
            {.name = "reactive mask", .texture = reactive},
            {.name = "antialiased light", .texture = smooth},
            {.name = "near blur", .texture = focus.near_part},
            {.name = "far blur", .texture = focus.far_part},
            {.name = "motion around tiles", .texture = motion.tiles},
            {.name = "blurred light", .texture = image},
            {.name = "bloom", .texture = bloom},
            {.name = "flares", .texture = flares.value()},
        };
        set_debug_textures(m_system.debug, textures);
        const DebugViewPass::Inputs inputs{
            .gbuffer   = gbuffer,
            .draws     = visible.opaque,
            .light     = light,
            .old_image = m_history.get_old_image(),
            .color     = color,
            .exposure  = exposure,
            .settings  = post_process->exposure,
            .focus     = get_focus_values(view, post_process->depth_of_field),
            .sky       = sky.mask,
            .clouds    = clouds.value(),
        };
        color = m_debug_view.add(frame, inputs);
#endif
        m_copy.add(frame, color, context.target);
        m_history.end_frame();

        // Overlay
#if WG_ENABLE_NON_RETAIL
        const DebugDrawPass::Target target{
            .texture      = context.target,
            .width        = m_target.width,
            .height       = m_target.height,
            .depth_extent = frame.extent,
        };
        const DebugShapes game_shapes = get_debug_shapes(context.scene.get_read_packet());
        m_debug_draw.add(frame, context.camera, game_shapes, gbuffer.depth, target);
        m_debug_draw.add(frame, context.camera, update_scene_shapes(frame), gbuffer.depth, target);
#endif
        return StatusCode::Ok;
    }

} // namespace wmoge::render
