// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "systems_internal.hpp"

#include <wmoge/simulation/simulation_systems.hpp>

namespace wmoge::simulation {

    void register_types(ecs::Registry& registry) noexcept {
        detail::register_lifetimes(registry);
        detail::register_transforms(registry);
        detail::register_rendering(registry);
    }

} // namespace wmoge::simulation
