// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "scene_shapes_internal.hpp"

#if WG_ENABLE_NON_RETAIL

    #include "../log_internal.hpp"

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

    } // namespace

    DebugShapes update_scene_shapes(const FrameBuild& frame) noexcept {
        const DebugState& debug = frame.system.debug;
        if (!debug.shows_bounds) {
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
        draw_bounds(frame, draw);
        return {.lines = draw.get_lines(), .shapes = draw.get_shapes(), .texts = draw.get_texts()};
    }

} // namespace wmoge::render::detail

#endif
