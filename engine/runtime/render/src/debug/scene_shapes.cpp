// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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
            frame.scene.get_decals().for_each([&](u32, const DecalInstanceDesc& placement) {
                const DecalInstanceDesc desc = frame.scene.get_placed_decal(placement);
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

        /** @brief Green volumes are in use, orange ones wait for their data. Blue boxes are reflection probes. */
        void draw_probes(const FrameBuild& frame, const debug_draw::DebugDraw& draw) noexcept {
            constexpr f32  PROBE_RADIUS = 0.05f;
            constexpr f32  MAX_DISTANCE = 10.0f; ///< Meters. Single probes farther away would hide everything.
            constexpr Vec3 HALF_SIZE    = {0.5f, 0.5f, 0.5f};
            for (const ProbeVolumeRecord& record : frame.scene.get_volumes().get_volumes()) {
                if (!record.is_alive) {
                    continue;
                }

                const debug_draw::DrawStyle style{
                    .color = record.is_visible ? ColorSrgb8{120, 255, 140, 255} : ColorSrgb8{255, 150, 60, 255},
                };
                draw.box(record.desc.transform, HALF_SIZE, style);
                const Vec3u counts = record.is_visible ? record.counts : Vec3u();
                for (u32 i = 0; i < counts.x * counts.y * counts.z; ++i) {
                    const Vec3u index        = {i % counts.x, i / counts.x % counts.y, i / (counts.x * counts.y)};
                    const auto  get_position = [&](usize axis) {
                        return counts[axis] > 1
                                   ? static_cast<f32>(index[axis]) / static_cast<f32>(counts[axis] - 1) - 0.5f
                                   : 0.0f;
                    };
                    const Vec3 position = math::transform_point(
                        record.desc.transform,
                        {get_position(0), get_position(1), get_position(2)}
                    );
                    if (math::length(position - frame.view.position) < MAX_DISTANCE) {
                        draw.sphere(position, PROBE_RADIUS, style);
                    }
                }
            }

            for (const ReflectionProbeRecord& record : frame.scene.get_reflections().get_probes()) {
                if (record.is_alive) {
                    draw.box(
                        record.desc.transform,
                        HALF_SIZE,
                        {.color = record.is_visible ? ColorSrgb8{90, 160, 255, 255} : ColorSrgb8{255, 150, 60, 255}}
                    );
                }
            }
        }

        /** @brief White volumes add fog, green ones remove it. */
        void draw_fog(const FrameBuild& frame, const debug_draw::DebugDraw& draw) noexcept {
            frame.scene.get_fog_volumes().for_each([&](u32, const FogVolumeDesc& desc) {
                const debug_draw::DrawStyle style{
                    .color =
                        desc.blend == FogBlend::Add ? ColorSrgb8{230, 230, 230, 255} : ColorSrgb8{120, 255, 140, 255},
                };
                draw.box(desc.transform, {0.5f, 0.5f, 0.5f}, style);
                if (desc.shape == FogShape::Sphere) {
                    const Affine3& box    = desc.transform;
                    f32            radius = 0.0f;
                    for (usize axis = 0; axis < 3; ++axis) {
                        const f32 size = math::length(Vec3(box[0][axis], box[1][axis], box[2][axis]));
                        radius         = axis == 0 ? size * 0.5f : std::min(radius, size * 0.5f);
                    }

                    draw.sphere(box.get_translation(), radius, style);
                }
            });
        }

    } // namespace

    DebugShapes update_scene_shapes(const FrameBuild& frame) noexcept {
        const DebugState& debug = frame.system.debug;
        if (!debug.shows_bounds && !debug.shows_lights && !debug.shows_effects && !debug.shows_probes
            && !debug.shows_fog) {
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

        if (debug.shows_probes) {
            draw_probes(frame, draw);
        }

        if (debug.shows_fog) {
            draw_fog(frame, draw);
        }

        return {.lines = draw.get_lines(), .shapes = draw.get_shapes(), .texts = draw.get_texts()};
    }

} // namespace wmoge::render::detail

#endif
