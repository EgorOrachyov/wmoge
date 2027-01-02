// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "frame_build_internal.hpp"

#include "exposure_pass_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/exposure.generated.hpp>
#include <wmoge/math/projection.hpp>

#include <cmath>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        WG_TWEAKABLE(bool, IS_SUN_ENABLED, true);
        WG_TWEAKABLE(bool, IS_AMBIENT_ENABLED, true);

        /** @brief Zeros for shaders that expect one of these structs. */
        struct NoInfo {
            byte zeros[std::max(sizeof(shaders::scene::LightInfo), sizeof(shaders::scene::FogInfo))] = {};
        };

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_view_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.heading("Light");
        panel.tweakable(IS_SUN_ENABLED);
        panel.tweakable(IS_AMBIENT_ENABLED);
    }
#endif

    shaders::scene::Set1 FrameBuild::get_common_set() const noexcept {
        // Without any light, shaders read only `light_info`.
        const shader::BufferRange unused = {.buffer = system.materials.get_buffer().handle};
        const auto get_range   = [&](const shader::BufferRange& range) { return range.buffer ? range : unused; };
        const auto get_texture = [&](const ShadowTexture& texture) {
            return texture.texture ? system.device.get_default_view(texture.texture) : system.textures.get_black_view();
        };
        return {
            .views           = view.buffer,
            .positions       = {.buffer = system.geometry.get_buffer(GeometryStream::Positions).handle},
            .attributes      = {.buffer = system.geometry.get_buffer(GeometryStream::Attributes).handle},
            .instances       = {.buffer = scene.get_instance_buffer().handle},
            .material_slots  = {.buffer = scene.get_slot_buffer().handle},
            .materials       = {.buffer = system.materials.get_buffer().handle},
            .light_info      = lights.info.buffer ? lights.info : view.no_info,
            .lights          = get_range(lights.lights),
            .view_cells      = get_range({.buffer = lights.cells.handle}),
            .shadow_tiles    = get_range(lights.tiles),
            .shadow_atlas    = get_texture(lights.atlas),
            .shadow_cascades = get_texture(lights.cascades),
            .shadow_sampler  = system.textures.get_nearest_clamp(),
            .cloud_shadow    = lights.cloud_shadow.texture ? system.device.get_default_view(lights.cloud_shadow.texture)
                                                           : system.textures.get_black_view(),
            .sky_cubemap     = system.device.get_default_view(
                lights.sky_cubemap.texture ? lights.sky_cubemap.texture : system.textures.get_empty_cubemap_texture()
            ),
        };
    }

    IndirectSet FrameBuild::get_indirect_set() const noexcept {
        IndirectSet               result{.inputs = indirect, .sampler = system.textures.get_linear_clamp()};
        const shader::BufferRange unused = {.buffer = system.materials.get_buffer().handle};
        for (shader::BufferRange* const range : {&result.inputs.volumes, &result.inputs.reflections}) {
            *range = range->buffer ? *range : unused;
        }

        for (rdg::TextureRef& texture : result.inputs.probes) {
            texture = texture ? texture : system.textures.get_empty_volume();
        }

        if (!result.inputs.cubemaps) {
            result.inputs.cubemaps = system.textures.get_empty_cubemaps();
        }

        return result;
    }

    FogSet FrameBuild::get_fog_set() const noexcept {
        FogSet result{.inputs = fog, .sampler = system.textures.get_linear_clamp()};
        if (!result.inputs.info.buffer) {
            result.inputs.info = view.no_info;
        }

        for (rdg::TextureRef* const texture : {&result.inputs.grid, &result.inputs.haze}) {
            *texture = *texture ? *texture : system.textures.get_empty_volume();
        }

        return result;
    }

    rdg::TextureRef FrameBuild::create_image(rdg::GraphName name, rhi::Format format) const noexcept {
        return graph.create_texture(name, {.format = format, .extent = extent});
    }

    void FrameBuild::read_common_set(rdg::PassBuilder& pass, Flags<rhi::ShaderStage> stages) const noexcept {
        pass.read(system.geometry.get_buffer(GeometryStream::Positions).ref, stages);
        pass.read(system.geometry.get_buffer(GeometryStream::Attributes).ref, stages);
        pass.read(scene.get_instance_buffer().ref, stages);
        pass.read(scene.get_slot_buffer().ref, stages);
        pass.read(system.materials.get_buffer().ref, stages);
        if (view.buffer_ref) {
            pass.read(view.buffer_ref, stages);
        }

        if (lights.cells.handle) {
            pass.read(lights.cells.ref, stages);
        }

        for (const ShadowTexture* const texture : {&lights.atlas, &lights.cascades}) {
            pass.read(texture->texture ? texture->ref : system.textures.get_black(), stages);
        }

        pass.read(lights.cloud_shadow.texture ? lights.cloud_shadow.ref : system.textures.get_black(), stages);
        pass.read(lights.sky_cubemap.texture ? lights.sky_cubemap.ref : system.textures.get_empty_cubemap(), stages);
    }

    Result<shader::BufferRange> copy_to_frame(rhi::Device& device, Span<const byte> data) noexcept {
        const auto memory = device.allocate_frame_data(data.size());
        WG_TRY(memory.status());
        std::memcpy(memory.value().data.data(), data.data(), data.size());
        return shader::BufferRange{
            .buffer = memory.value().buffer,
            .offset = memory.value().offset,
            .size   = data.size(),
        };
    }

    /** @brief Copy the view to a buffer of its own and replace the exposure with the one from the GPU. */
    static void add_view_pass(rdg::RenderGraph& graph, ViewHistory& history, bool is_automatic, ViewState& view) {
        struct Part {
            u32 source      = 0; ///< In `ExposureState`.
            u32 destination = 0; ///< In `View`.
        };

        using shaders::exposure::ExposureState;
        using shaders::scene::View;
        static_assert(offsetof(View, exposure) < offsetof(View, previous_exposure));
        constexpr Part EXPOSURE{.source = offsetof(ExposureState, exposure), .destination = offsetof(View, exposure)};
        constexpr Part PREVIOUS{
            .source      = offsetof(ExposureState, previous_exposure),
            .destination = offsetof(View, previous_exposure),
        };
        history.view.import(graph, "view");
        const shader::BufferRange source = view.buffer;
        graph.add_pass(
            "prepare view",
            [&](rdg::PassBuilder& pass) {
                pass.copy_source(history.exposure_state.ref);
                pass.copy_destination(history.view.ref);
            },
            [=, state = history.exposure_state.handle, target = history.view.handle](rdg::PassContext& context) {
                rhi::CommandBuffer& commands = context.get_command_buffer();
                u32                 offset   = 0;
                const auto          copy     = [&](const Part& part) {
                    commands.copy_buffer({
                        .source             = source.buffer,
                        .source_offset      = source.offset + offset,
                        .destination        = target,
                        .destination_offset = offset,
                        .size               = part.destination - offset,
                    });
                    commands.copy_buffer({
                        .source             = state,
                        .source_offset      = part.source,
                        .destination        = target,
                        .destination_offset = part.destination,
                        .size               = sizeof(f32),
                    });
                    offset = part.destination + sizeof(f32);
                };
                if (is_automatic) {
                    copy(EXPOSURE);
                }

                copy(PREVIOUS);
                if (offset < sizeof(View)) {
                    commands.copy_buffer({
                        .source             = source.buffer,
                        .source_offset      = source.offset + offset,
                        .destination        = target,
                        .destination_offset = offset,
                        .size               = sizeof(View) - offset,
                    });
                }
            }
        );
        view.buffer     = {.buffer = history.view.handle};
        view.buffer_ref = history.view.ref;
    }

    Status make_view(
        RenderSystemState&   system,
        const RenderContext& context,
        const Exposure&      exposure,
        const ViewSetup&     setup,
        ViewHistory&         history,
        ViewState&           out_view
    ) noexcept {
        const Camera&           camera      = context.camera;
        const SceneState&       scene       = context.scene.get_state();
        const DirectionalLight& sun         = scene.get_sun();
        const SkyLight&         light       = scene.get_sky_light();
        const Environment&      environment = scene.get_environment();
        const Vec2              resolution  = {
            static_cast<f32>(setup.extent.width),
            static_cast<f32>(setup.extent.height),
        };
        const Vec2    jitter          = {setup.jitter.x / resolution.x, setup.jitter.y / resolution.y};
        const Affine3 view_from_world = math::inverse_rigid(camera.world_from_camera);
        const Mat4    clip_from_view =
            math::perspective_infinite(camera.vertical_fov, resolution.x / resolution.y, camera.near_distance);
        const Mat4 steady_clip_from_world = clip_from_view * view_from_world;

        // Image coordinates grow downward, clip coordinates upward.
        Mat4 offset;
        offset[0][3]               = jitter.x * 2.0f;
        offset[1][3]               = jitter.y * -2.0f;
        const Mat4 clip_from_world = offset * steady_clip_from_world;

        // The GPU replaces the automatic exposure, except in the first image.
        const bool is_automatic = exposure.mode == ExposureMode::Automatic && setup.allows_automatic_exposure;
        const f32  ev = is_automatic ? std::clamp(exposure.ev, exposure.min_ev, exposure.max_ev) : exposure.ev;
        const bool keeps_factor = is_automatic && history.is_valid;
        const f32  factor       = keeps_factor ? history.exposure : get_exposure_factor(ev - exposure.compensation);

        out_view.gpu = {
            .clip_from_world          = clip_from_world,
            .world_from_clip          = math::inverse(clip_from_world),
            .previous_clip_from_world = history.is_valid ? history.clip_from_world : steady_clip_from_world,
            .view_from_world          = view_from_world,
            .camera_position          = camera.world_from_camera.get_translation(),
            .time                     = static_cast<f32>(context.time.seconds),
            .sun_direction            = -sun.direction,
            .exposure                 = factor,
            .sun_illuminance          = IS_SUN_ENABLED ? light.sun_at_ground : Vec3(),
            .near_distance            = camera.near_distance,
            .ambient_above            = IS_AMBIENT_ENABLED ? light.ambient_above : Vec3(),
            .frame                    = system.frame,
            .resolution               = resolution,
            .pixel_size               = {1.0f / resolution.x, 1.0f / resolution.y},
            .jitter                   = jitter,
            .mip_bias                 = setup.mip_bias,
            .previous_exposure        = history.is_valid ? history.exposure : factor,
            .cloud_height             = environment.clouds.base_height,
            .cloud_shadow_scale       = setup.has_cloud_shadow ? 1.0f / CLOUD_SHADOW_WIDTH : 0.0f,
            .ambient_below            = IS_AMBIENT_ENABLED ? light.ambient_below : Vec3(),
            .has_sky_cubemap          = IS_AMBIENT_ENABLED && setup.has_sky_cubemap ? 1u : 0u,
        };
        static_assert(std::size(shaders::scene::View{}.light_groups) == LightGroups::LAMP_COUNT);
        for (u32 i = 0; i < LightGroups::LAMP_COUNT; ++i) {
            const Color& group           = scene.get_light_groups().colors[i];
            out_view.gpu.light_groups[i] = {group.r, group.g, group.b, 0.0f};
        }

        out_view.frustum    = math::extract_frustum(clip_from_world);
        out_view.position   = out_view.gpu.camera_position;
        out_view.time       = context.time.seconds;
        out_view.size_scale = 1.0f / std::tan(camera.vertical_fov * 0.5f);

        const auto buffer = copy_to_frame(system.device, out_view.gpu);
        WG_TRY(buffer.status());
        out_view.buffer    = buffer.value();
        const auto no_info = copy_to_frame(system.device, NoInfo{});
        WG_TRY(no_info.status());
        out_view.no_info = no_info.value();
        if (is_automatic || history.has_state_exposure) {
            history.exposure_state.import(context.graph, "exposure");
        }

        if (history.has_state_exposure) {
            add_view_pass(context.graph, history, is_automatic, out_view);
        }

        history.clip_from_world    = steady_clip_from_world;
        history.exposure           = factor;
        history.is_valid           = true;
        history.has_state_exposure = is_automatic;
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
