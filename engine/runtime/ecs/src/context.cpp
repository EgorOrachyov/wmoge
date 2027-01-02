// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/context.hpp>

#include "world_state_internal.hpp"

namespace wmoge::ecs {

    bool Context::contains(Entity entity) const noexcept {
        return m_world.get_state().storage.find(entity) != nullptr;
    }

    wmoge::Optional<EntityGroup> Context::find_group(Entity entity) const noexcept {
        const detail::EntityStorage& storage = m_world.get_state().storage;
        const detail::EntitySlot*    slot    = storage.find(entity);
        return slot ? wmoge::Optional<EntityGroup>(storage.get_group(slot->chunk->group)) : std::nullopt;
    }

} // namespace wmoge::ecs
