// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "systems_internal.hpp"

#include <wmoge/simulation/input.hpp>
#include <wmoge/simulation/simulation_systems.hpp>

namespace wmoge::simulation {

    void register_types(ecs::Registry& registry) noexcept {
        registry.add_world_data<WorldInput>();
        detail::register_lifetimes(registry);
        detail::register_transforms(registry);
        detail::register_rendering(registry);
        detail::register_post_process(registry);
    }

} // namespace wmoge::simulation
