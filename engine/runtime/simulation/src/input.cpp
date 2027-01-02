// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/simulation/input.hpp>

#include <algorithm>

namespace wmoge::simulation {

    const input::ActionState& WorldInput::get(StringId action) const noexcept {
        static constexpr input::ActionState AT_REST;
        const auto                          found = std::ranges::find(actions, action, &input::ActionState::name);
        return found != actions.end() ? *found : AT_REST;
    }

    void set_input(ecs::World& world, const input::InputSystem& input) noexcept {
        auto& actions = world.get_data<WorldInput>().actions;
        actions.clear();
        actions.append(input.get_actions());
    }

    void clear_input(ecs::World& world) noexcept {
        world.get_data<WorldInput>().actions.clear();
    }

} // namespace wmoge::simulation
