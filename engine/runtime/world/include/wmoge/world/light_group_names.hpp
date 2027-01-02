// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::world {

    /**
     * @brief World data with the names of the light groups, in the order of the scene file.
     *
     * WorldManager sets it before it creates the objects of the scene. In a world without a scene, set it by hand.
     */
    struct LightGroupNames {
        static constexpr StringView NAME      = "wmoge.world.LightGroupNames";
        static constexpr usize      MAX_COUNT = 6;

        struct Group {
            StringId   id;
            StringView name; ///< Lives as long as the world.
        };

        FixedArray<Group, MAX_COUNT> groups;

        void add(StringView name) noexcept { groups.push_back({StringId::from_string(name), name}); }

        /** @brief Return the number of a group, which starts with one, or zero if the scene does not list it. */
        [[nodiscard]] u8 find(StringId group) const noexcept {
            for (usize i = 0; i < groups.size(); ++i) {
                if (groups[i].id == group) {
                    return static_cast<u8>(i + 1);
                }
            }

            return 0;
        }
    };

} // namespace wmoge::world
