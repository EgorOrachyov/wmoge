// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/ecs/commands.hpp>

#include "world_state_internal.hpp"

#include <cstring>
#include <memory>

namespace wmoge::ecs {

    namespace {

        using detail::CommandPage;
        using detail::CommandRecord;
        using detail::CommandType;

        void record(detail::WorldState& state, detail::CommandList& list, CommandRecord command, const void* value) {
            u32 value_size = 0;
            if (value && command.component != INVALID_COMPONENT) {
                value_size        = state.registry().get_component_info(command.component).size;
                command.has_value = value_size != 0;
            }

            command.size = (static_cast<u32>(sizeof(CommandRecord)) + value_size + 7) & ~u32{7};
            if (!list.last || list.last->size + command.size > CommandPage::CAPACITY) {
                auto* page = std::construct_at(reinterpret_cast<CommandPage*>(state.pages.acquire()));
                (list.last ? list.last->next : list.first) = page;
                list.last                                  = page;
            }

            byte* target = list.last->data() + list.last->size;
            std::construct_at(reinterpret_cast<CommandRecord*>(target), command);
            if (value_size) {
                std::memcpy(target + sizeof(CommandRecord), value, value_size);
            }

            list.last->size += command.size;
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
        for (const Entity entity : entities) {
            destroy(entity);
        }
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
