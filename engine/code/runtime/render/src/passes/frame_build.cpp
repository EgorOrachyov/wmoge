// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "frame_build_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/math/projection.hpp>

#include <cmath>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        WG_TWEAKABLE(bool, IS_SUN_ENABLED, true);
        WG_TWEAKABLE(bool, IS_AMBIENT_ENABLED, true);

        [[nodiscard]] Vec3 to_vec3(const Color& color, f32 scale) noexcept {
            return Vec3(color.r, color.g, color.b) * scale;
        }

        /** @brief Return the factor that brings the brightest value of the exposure to one. */
        [[nodiscard]] f32 get_exposure_factor(f32 ev) noexcept {
            return 1.0f / (1.2f * std::exp2(ev));
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_view_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.heading("Light");
        panel.tweakable(IS_SUN_ENABLED);
        panel.tweakable(IS_AMBIENT_ENABLED);
    }
#endif

    shaders::scene::Set1 FrameBuild::get_common_set() const noexcept {
        return {
            .views          = view.buffer,
            .positions      = {.buffer = system.geometry.get_buffer(GeometryStream::Positions).handle},
            .attributes     = {.buffer = system.geometry.get_buffer(GeometryStream::Attributes).handle},
            .instances      = {.buffer = scene.get_instance_buffer().handle},
            .material_slots = {.buffer = scene.get_slot_buffer().handle},
            .materials      = {.buffer = system.materials.get_buffer().handle},
        };
    }

    rdg::TextureRef FrameBuild::create_image(rdg::GraphName name, rhi::Format format) const noexcept {
        return graph.create_texture(name, {.format = format, .extent = extent});
    }

    void dispatch_image(rhi::CommandBuffer& commands, const rhi::Extent3D& extent) noexcept {
        constexpr u32 GROUP_SIZE = 8;
        commands.dispatch((extent.width + GROUP_SIZE - 1) / GROUP_SIZE, (extent.height + GROUP_SIZE - 1) / GROUP_SIZE);
    }

    void FrameBuild::read_common_set(rdg::PassBuilder& pass, Flags<rhi::ShaderStage> stages) const noexcept {
        pass.read(system.geometry.get_buffer(GeometryStream::Positions).ref, stages);
        pass.read(system.geometry.get_buffer(GeometryStream::Attributes).ref, stages);
        pass.read(scene.get_instance_buffer().ref, stages);
        pass.read(scene.get_slot_buffer().ref, stages);
        pass.read(system.materials.get_buffer().ref, stages);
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

    Status make_view(
        RenderSystemState&         system,
        const RenderContext&       context,
        const PostProcessSettings& post_process,
        const RenderTarget&        target,
        ViewHistory&               history,
        ViewState&                 out_view
    ) noexcept {
        const Camera&           camera          = context.camera;
        const SceneState&       scene           = context.scene.get_state();
        const DirectionalLight& sun             = scene.get_sun();
        const Environment&      environment     = scene.get_environment();
        const Vec2              resolution      = {static_cast<f32>(target.width), static_cast<f32>(target.height)};
        const Affine3           view_from_world = math::inverse_rigid(camera.world_from_camera);
        const Mat4              clip_from_view =
            math::perspective_infinite(camera.vertical_fov, resolution.x / resolution.y, camera.near_distance);
        const Mat4 clip_from_world = clip_from_view * view_from_world;

        out_view.gpu = {
            .clip_from_world          = clip_from_world,
            .world_from_clip          = math::inverse(clip_from_world),
            .previous_clip_from_world = history.is_valid ? history.clip_from_world : clip_from_world,
            .view_from_world          = view_from_world,
            .camera_position          = camera.world_from_camera.get_translation(),
            .time                     = static_cast<f32>(context.time.seconds),
            .sun_direction            = -sun.direction,
            .exposure                 = get_exposure_factor(post_process.exposure.ev),
            .sun_illuminance          = IS_SUN_ENABLED ? to_vec3(sun.color, sun.intensity) : Vec3(),
            .near_distance            = camera.near_distance,
            .ambient_luminance =
                IS_AMBIENT_ENABLED ? to_vec3(environment.ambient_color, environment.ambient_intensity) : Vec3(),
            .frame      = system.frame,
            .resolution = resolution,
            .pixel_size = {1.0f / resolution.x, 1.0f / resolution.y},
        };
        history             = {.clip_from_world = clip_from_world, .is_valid = true};
        out_view.frustum    = math::extract_frustum(clip_from_world);
        out_view.position   = out_view.gpu.camera_position;
        out_view.size_scale = 1.0f / std::tan(camera.vertical_fov * 0.5f);

        const auto buffer =
            copy_to_frame(system.device, std::as_bytes(Span<const shaders::scene::View>(&out_view.gpu, 1)));
        WG_TRY(buffer.status());
        out_view.buffer = buffer.value();
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
