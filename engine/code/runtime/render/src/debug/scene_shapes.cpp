// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "scene_shapes_internal.hpp"

#if WG_ENABLE_NON_RETAIL

    #include "../log_internal.hpp"
    #include "../passes/decal_pass_internal.hpp"

    #include <wmoge/math/intersection.hpp>

namespace wmoge::render::detail {

    namespace {

        void draw_bounds(const FrameBuild& frame, const debug_draw::DebugDraw& draw) noexcept {
            const Span<const Sphere> spheres = frame.scene.get_spheres();
            for (u32 i = 0; i < spheres.size(); ++i) {
                const InstanceRecord& record = frame.scene.get_record(i);
                if (record.draw_set != DrawGroups::NO_SET && math::overlaps(frame.view.frustum, spheres[i])) {
                    draw.sphere(spheres[i].center, spheres[i].radius, {.color = {90, 200, 255}});
                }
            }
        }

        /** @brief Red lights lost their shadow or do not shine, yellow ones wait for their shadow. */
        void draw_lights(const FrameBuild& frame, const debug_draw::DebugDraw& draw) noexcept {
            const SceneLights&            lights  = frame.scene.get_lights();
            const Span<const LightRecord> records = lights.get_lights();
            for (u32 i = 0; i < records.size(); ++i) {
                const LightDesc& desc = records[i].desc;
                if (!records[i].is_alive || !math::overlaps(frame.view.frustum, get_light_bounds(desc))) {
                    continue;
                }

                const ShadowState           state = lights.get_shadows().get_state(i);
                const debug_draw::DrawStyle style{
                    .color = state == ShadowState::NoSpace   ? ColorSrgb8{255, 70, 60, 255}
                             : state == ShadowState::Waiting ? ColorSrgb8{255, 220, 60, 255}
                                                             : ColorSrgb8{230, 230, 230, 255},
                };
                if (desc.type == LightType::Point) {
                    draw.sphere(desc.position, desc.range, style);
                } else {
                    draw.cone(desc.position, desc.direction, desc.range, 2.0f * desc.outer_angle, style);
                }
            }
        }

        void draw_effects(const FrameBuild& frame, const debug_draw::DebugDraw& draw) noexcept {
            frame.scene.get_decals().for_each([&](u32, const DecalInstanceDesc& desc) {
                if (math::overlaps(frame.view.frustum, get_decal_bounds(desc))) {
                    draw.box(desc.transform, {0.5f, 0.5f, 0.5f}, {.color = {255, 130, 200}});
                }
            });
            frame.scene.get_fake_lights().for_each([&](u32, const FakeLightDesc& desc) {
                const debug_draw::DrawStyle style{.color = {255, 210, 90}};
                if (!math::overlaps(frame.view.frustum, Sphere{.center = desc.position, .radius = desc.range})) {
                    return;
                }

                if (desc.type == LightType::Point) {
                    draw.sphere(desc.position, desc.range, style);
                } else {
                    draw.cone(desc.position, desc.direction, desc.range, 2.0f * desc.outer_angle, style);
                }
            });
            frame.scene.get_flares().for_each([&](u32, const FlareDesc& desc) {
                constexpr f32 LENGTH = 0.5f;
                draw.arrow(desc.position, desc.position + desc.direction * LENGTH, {.color = {120, 255, 140}});
            });
        }

    } // namespace

    DebugShapes update_scene_shapes(const FrameBuild& frame) noexcept {
        const DebugState& debug = frame.system.debug;
        if (!debug.shows_bounds && !debug.shows_lights && !debug.shows_effects) {
            return {};
        }

        debug_draw::DebugDraw& draw = frame.scene.debug_shapes;
        if (!frame.scene.has_debug_shapes) {
            const Status status = draw.reserve({.max_lines = 16'384, .max_shapes = 8'192, .max_texts = 1'024});
            if (!status) {
                WG_LOG_ERROR(LOG_RENDER, "Cannot reserve memory for debug shapes: {}", status);
                return {};
            }

            frame.scene.has_debug_shapes = true;
        }

        draw.begin_frame(0.0);
        if (debug.shows_bounds) {
            draw_bounds(frame, draw);
        }

        if (debug.shows_lights) {
            draw_lights(frame, draw);
        }

        if (debug.shows_effects) {
            draw_effects(frame, draw);
        }

        return {.lines = draw.get_lines(), .shapes = draw.get_shapes(), .texts = draw.get_texts()};
    }

} // namespace wmoge::render::detail

#endif
