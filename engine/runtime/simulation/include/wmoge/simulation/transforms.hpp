// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/math/transform.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/world/scene_data.generated.hpp>

namespace wmoge::simulation {

    /** @brief Move an object at once. It is never drawn between both places. */
    inline void
    teleport(world::Transform& transform, DrawTransform& drawn, const wmoge::Transform& destination) noexcept {
        transform.value     = destination;
        drawn.is_continuous = false;
    }

} // namespace wmoge::simulation
