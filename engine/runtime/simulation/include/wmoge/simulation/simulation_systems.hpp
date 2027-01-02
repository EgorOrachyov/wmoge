// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>

namespace wmoge::ecs {

    class Registry;

} // namespace wmoge::ecs

namespace wmoge::simulation {

    /**
     * @brief Register the built-in components and systems. Call it once, beside `world::register_types`.
     *
     * | System | List | Effect |
     * | --- | --- | --- |
     * | `expire_lifetimes` | `logic` | Destroys entities whose Lifetime is over, at the next `sync` |
     * | `update_transforms` | `logic` | Moves children with their parents |
     * | `store_transforms` | `tick` | Remembers placements before anything moves |
     * | `interpolate_transforms` | `frame` | Calculates DrawTransform between the last two ticks |
     * | `attach_draw_transforms` | `frame` | Moves the drawn placement of children with their parents |
     *
     * The groups in `frame/groups/` contain them in the right order.
     */
    WG_ENGINE_API void register_types(ecs::Registry& registry) noexcept;

} // namespace wmoge::simulation
