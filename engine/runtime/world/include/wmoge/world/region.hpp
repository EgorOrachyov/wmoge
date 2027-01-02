// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::world {

    /** @brief Progress of a region. Requests ask for Ready or Active, and Unloaded takes a request back. */
    enum class RegionState : u8 {
        Unloaded,   ///< Not in memory.
        Loading,    ///< Assets load, and entities are prepared in the background.
        Ready,      ///< Everything is in memory, but no entity exists in the world yet.
        Activating, ///< Entities are added over several frames.
        Active,     ///< All entities exist.
        Failed,     ///< Stays until every request is taken back.
    };

    /** @brief Name of the request that a scene makes for its regions marked `load: Start`. */
    inline constexpr StringId START_REQUEST = StringId::from_string("start");

    /** @brief World message, sent when all entities of a region exist. */
    struct RegionActivated {
        static constexpr StringView NAME = "wmoge.world.RegionActivated";

        StringId region;
    };

    /**
     * @brief World message with which systems request a region, like World::request_region.
     * The world must run `apply_region_requests`. Requests in the same step under one name have no order.
     */
    struct RegionRequest {
        static constexpr StringView NAME = "wmoge.world.RegionRequest";

        StringId    region;
        StringId    requester;
        RegionState state = RegionState::Active;
    };

} // namespace wmoge::world
