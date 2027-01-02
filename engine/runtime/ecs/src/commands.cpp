// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/commands.hpp>

#include "world_state_internal.hpp"

#include <algorithm>
#include <cstring>
#include <memory>

namespace wmoge::ecs {

    namespace {

        using detail::CommandPage;
        using detail::CommandRecord;
        using detail::CommandType;

        /** @brief Write one record. Return how many of the entities fit into it. */
        usize record(
            detail::WorldState&  state,
            detail::CommandList& list,
            CommandRecord        command,
            const void*          value,
            Span<const Entity>   entities = {}
        ) {
            u32 value_size = 0;
            if (value && command.component != INVALID_COMPONENT) {
                value_size        = state.registry().get_component_info(command.component).size;
                command.has_value = value_size != 0;
            }

            // A list may be split, but only when its first entity still fits.
            const u32 fixed_size = static_cast<u32>(sizeof(CommandRecord)) + detail::get_value_space(value_size);
            const u32 min_size   = fixed_size + (entities.empty() ? 0 : static_cast<u32>(sizeof(Entity)));
            if (!list.last || list.last->size + min_size > CommandPage::CAPACITY) {
                auto* page = std::construct_at(reinterpret_cast<CommandPage*>(state.pages.acquire()));
                (list.last ? list.last->next : list.first) = page;
                list.last                                  = page;
            }

            const usize space = CommandPage::CAPACITY - list.last->size - fixed_size;
            const usize count = (std::min)(entities.size(), space / sizeof(Entity));
            command.size      = fixed_size + static_cast<u32>(count * sizeof(Entity));

            byte* target = list.last->data() + list.last->size;
            std::construct_at(reinterpret_cast<CommandRecord*>(target), command);
            if (value_size) {
                std::memcpy(target + sizeof(CommandRecord), value, value_size);
            }

            if (count) {
                std::memcpy(target + fixed_size, entities.data(), count * sizeof(Entity));
            }

            list.last->size += command.size;
            return count;
        }

        void record_list(
            detail::WorldState&  state,
            detail::CommandList& list,
            const CommandRecord& command,
            const void*          value,
            Span<const Entity>   entities
        ) {
            while (!entities.empty()) {
                entities = entities.subspan(record(state, list, command, value, entities));
            }
        }

    } // namespace

    Entity Commands::create(EntityGroup group) noexcept {
        detail::WorldState& state  = m_world.get_state();
        const Entity        entity = state.storage.reserve_entity();
        if (!entity) {
            state.report_full();
            return {};
        }

        record(state, m_list, {.type = CommandType::Create, .entity = entity, .group = group}, nullptr);
        return entity;
    }

    void Commands::destroy(Entity entity) noexcept {
        if (entity) {
            record(m_world.get_state(), m_list, {.type = CommandType::Destroy, .entity = entity}, nullptr);
        }
    }

    void Commands::destroy(Span<const Entity> entities) noexcept {
        record_list(m_world.get_state(), m_list, {.type = CommandType::DestroyList}, nullptr, entities);
    }

    void Commands::add(Entity entity, ComponentId component, const void* value) noexcept {
        if (entity) {
            record(
                m_world.get_state(),
                m_list,
                {.type = CommandType::Add, .component = component, .entity = entity},
                value
            );
        }
    }

    void Commands::remove(Entity entity, ComponentId component) noexcept {
        if (entity) {
            record(
                m_world.get_state(),
                m_list,
                {.type = CommandType::Remove, .component = component, .entity = entity},
                nullptr
            );
        }
    }

    void Commands::add(Span<const Entity> entities, ComponentId component, const void* value) noexcept {
        const CommandRecord command{.type = CommandType::AddList, .component = component};
        record_list(m_world.get_state(), m_list, command, value, entities);
    }

    void Commands::remove(Span<const Entity> entities, ComponentId component) noexcept {
        const CommandRecord command{.type = CommandType::RemoveList, .component = component};
        record_list(m_world.get_state(), m_list, command, nullptr, entities);
    }

    ComponentId Commands::find_component(const TypeKey& key) const noexcept {
        return m_world.get_state().registry().get_component(key);
    }

    Entity Commands::instantiate_one(
        const EntityPrefab& prefab,
        EntityGroup         group,
        ComponentId         component,
        const void*         value
    ) noexcept {
        detail::WorldState& state = m_world.get_state();
        const Entity        root  = state.storage.reserve_entity();
        if (!root) {
            state.report_full();
            return {};
        }

        record(
            state,
            m_list,
            {.type      = CommandType::Instantiate,
             .component = component,
             .entity    = root,
             .group     = group,
             .prefab    = &prefab},
            value
        );
        return root;
    }

    void Commands::instantiate(
        const EntityPrefab& prefab,
        EntityGroup         group,
        ComponentId         component,
        const void*         value
    ) noexcept {
        record(
            m_world.get_state(),
            m_list,
            {.type = CommandType::Instantiate, .component = component, .group = group, .prefab = &prefab},
            value
        );
    }

} // namespace wmoge::ecs
