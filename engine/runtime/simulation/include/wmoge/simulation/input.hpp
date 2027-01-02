// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/input/input_files.hpp>
#include <wmoge/input/input_system.hpp>

namespace wmoge::simulation {

    /**
     * @brief World data with the values of all actions in this frame.
     *
     * An action that is not in the list is at rest, so a world without input needs no special case. Tests fill the
     * list themselves.
     */
    struct WorldInput {
        static constexpr StringView NAME = "wmoge.simulation.WorldInput";

        FixedArray<input::ActionState, input::MAX_ACTIONS> actions;

        /** @brief Return an action by a name such as "gameplay.interact". */
        [[nodiscard]] WG_ENGINE_API const input::ActionState& get(StringId action) const noexcept;

        [[nodiscard]] bool is_active(StringId action) const noexcept { return get(action).is_active; }
        [[nodiscard]] bool is_pressed(StringId action) const noexcept { return get(action).is_pressed; }
        [[nodiscard]] bool is_released(StringId action) const noexcept { return get(action).is_released; }

        /** @brief Return the number of an axis, a direction or the angles of a look, depending on the action. */
        [[nodiscard]] Vec2 get_value(StringId action) const noexcept { return get(action).value; }
    };

    /** @brief Copy all actions into a world. Call it once per frame before the frame graph. */
    WG_ENGINE_API void set_input(ecs::World& world, const input::InputSystem& input) noexcept;

    /** @brief Put all actions of a world at rest, because another one receives the input now. */
    WG_ENGINE_API void clear_input(ecs::World& world) noexcept;

} // namespace wmoge::simulation
