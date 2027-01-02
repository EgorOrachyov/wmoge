// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/schema/schema.hpp>

#include <bit>

namespace wmoge::world {

    static_assert(sizeof(schema::EntityRef) == sizeof(u64));

    /** @brief Return the entity that a field of type `entity` refers to. It may no longer exist. */
    [[nodiscard]] inline ecs::Entity to_entity(const schema::EntityRef& reference) noexcept {
        return ecs::Entity::from_hash(reference.handle().hash());
    }

    /** @brief Return the value for a field of type `entity`, such as the one of `Parent`. */
    [[nodiscard]] inline schema::EntityRef to_reference(ecs::Entity entity) noexcept {
        return std::bit_cast<schema::EntityRef>(entity);
    }

} // namespace wmoge::world
