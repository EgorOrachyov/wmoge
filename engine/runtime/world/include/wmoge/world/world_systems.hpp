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

namespace wmoge::world {

    /**
     * @brief Register the components, messages, world data and systems of worlds.
     *
     * | System | Effect |
     * | --- | --- |
     * | `destroy_orphans` | Destroys entities whose parent is gone, at the next `sync` |
     * | `apply_region_requests` | Passes on each RegionRequest, which takes effect in the next frame |
     *
     * Every WorldDefinition for a WorldManager needs a registry with these types.
     */
    WG_ENGINE_API void register_types(ecs::Registry& registry) noexcept;

} // namespace wmoge::world
