// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/ecs/context.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/world/scene_data.generated.hpp>

namespace wmoge::world {

    struct SpawnDesc {
        wmoge::Transform transform{};      ///< Placement of the root. Its parts follow through their `Parent`.
        ecs::Entity      same_region_as{}; ///< Existing entity whose region owns the object. Null for the scene.
    };

    /**
     * @brief Create an object from a prefab at the next `sync`. Works in every system, including parallel ones.
     *
     * The service SceneAssets must be available. The prefab must stay loaded as long as the object uses its assets.
     *
     * @return The root for further commands. Null if the prefab is not loaded, the world is full or the entity that
     * selects the region is gone.
     */
    WG_ENGINE_API ecs::Entity spawn(ecs::Context& context, Handle<Prefab> prefab, const SpawnDesc& desc) noexcept;

    /** @brief Create one object per transform. */
    WG_ENGINE_API void spawn(
        ecs::Context&         context,
        Handle<Prefab>        prefab,
        Span<const Transform> transforms,
        ecs::Entity           same_region_as = {}
    ) noexcept;

    inline ecs::Entity
    spawn(ecs::Context& context, const schema::AssetRef<Prefab>& prefab, const SpawnDesc& desc) noexcept {
        return spawn(context, prefab.handle(), desc);
    }

    inline void spawn(
        ecs::Context&                   context,
        const schema::AssetRef<Prefab>& prefab,
        Span<const Transform>           transforms,
        ecs::Entity                     same_region_as = {}
    ) noexcept {
        spawn(context, prefab.handle(), transforms, same_region_as);
    }

} // namespace wmoge::world
