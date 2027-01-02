// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/world/spawn.hpp>

#include "log_internal.hpp"

#include <wmoge/core/optional.hpp>
#include <wmoge/world/scene_assets.hpp>
#include <wmoge/world/world_services.hpp>

namespace wmoge::world {

    namespace {

        [[nodiscard]] const ecs::EntityPrefab* find_prefab(const ecs::Context& context, Handle<Prefab> prefab) {
            const ecs::EntityPrefab* const entities = context.get_service<SceneAssets>().find_prefab(prefab);
            if (!entities) {
                WG_LOG_ERROR(LOG_WORLD, "Nothing is spawned, because the prefab is not loaded");
            }

            return entities;
        }

        /** @brief Return the group for new objects, or nothing if the entity that selects it is gone. */
        [[nodiscard]] wmoge::Optional<ecs::EntityGroup>
        find_group(const ecs::Context& context, ecs::Entity same_region_as) noexcept {
            return same_region_as ? context.find_group(same_region_as) : ecs::EntityGroup{};
        }

    } // namespace

    ecs::Entity spawn(ecs::Context& context, Handle<Prefab> prefab, const SpawnDesc& desc) noexcept {
        const ecs::EntityPrefab* const entities = find_prefab(context, prefab);
        const auto                     group    = find_group(context, desc.same_region_as);
        if (!entities || !group) {
            return {};
        }

        return context.commands().instantiate(*entities, Transform{desc.transform}, *group);
    }

    void spawn(
        ecs::Context&         context,
        Handle<Prefab>        prefab,
        Span<const Transform> transforms,
        ecs::Entity           same_region_as
    ) noexcept {
        const ecs::EntityPrefab* const entities = find_prefab(context, prefab);
        const auto                     group    = find_group(context, same_region_as);
        if (entities && group) {
            context.commands().instantiate(*entities, transforms, *group);
        }
    }

} // namespace wmoge::world
