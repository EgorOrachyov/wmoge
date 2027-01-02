// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/registry.hpp>

#include "growth_internal.hpp"
#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>

namespace wmoge::ecs {

    namespace {

        [[nodiscard]] TypeIndex get_type(const HashMap<StringId, TypeIndex>& table, const TypeKey& key) noexcept {
            const TypeIndex* type = table.find(key.id);
            WG_VERIFY(type, key.name);
            return *type;
        }

    } // namespace

    ComponentId Registry::find_component(StringId name) const noexcept {
        const TypeIndex* component = m_component_ids.find(name);
        return component ? *component : INVALID_COMPONENT;
    }

    const ComponentInfo& Registry::get_component_info(ComponentId component) const noexcept {
        return m_components[component].info;
    }

    ComponentId Registry::get_component(const TypeKey& key) const noexcept {
        return get_type(m_component_ids, key);
    }

    TypeIndex Registry::get_world_data(const TypeKey& key) const noexcept {
        return get_type(m_world_data_ids, key);
    }

    TypeIndex Registry::get_message(const TypeKey& key) const noexcept {
        return get_type(m_message_ids, key);
    }

    void Registry::add_component(const detail::ComponentRecord& record, Span<const TypeKey> companions) noexcept {
        const TypeKey& key = record.info.key;
        if (!check(key, m_component_ids, m_components.size())) {
            return;
        }

        const auto component = static_cast<ComponentId>(m_components.size());
        detail::push(m_components, record, WG_ALLOC_META("ecs components"));
        detail::make_room(m_component_ids, 1, WG_ALLOC_META("ecs component names"));
        m_component_ids.insert(key.id, component);
        for (const TypeKey& companion : companions) {
            add_companion({key, companion});
        }
    }

    void Registry::add_companion(const detail::CompanionRecord& record) noexcept {
        if (m_is_frozen) {
            WG_LOG_ERROR(LOG_ECS, "A companion of '{}' came after the first world definition", record.component.name);
            m_has_errors = true;
            return;
        }

        detail::push(m_companions, record, WG_ALLOC_META("ecs companions"));
    }

    void Registry::add_world_data(const detail::WorldDataRecord& record) noexcept {
        if (check(record.key, m_world_data_ids, m_world_data.size())) {
            const auto type = static_cast<TypeIndex>(m_world_data.size());
            detail::push(m_world_data, record, WG_ALLOC_META("ecs world data"));
            detail::make_room(m_world_data_ids, 1, WG_ALLOC_META("ecs world data names"));
            m_world_data_ids.insert(record.key.id, type);
        }
    }

    void Registry::add_message(const detail::MessageRecord& record) noexcept {
        if (check(record.key, m_message_ids, m_messages.size())) {
            const auto type = static_cast<TypeIndex>(m_messages.size());
            detail::push(m_messages, record, WG_ALLOC_META("ecs messages"));
            detail::make_room(m_message_ids, 1, WG_ALLOC_META("ecs message names"));
            m_message_ids.insert(record.key.id, type);
        }
    }

    void Registry::add_system(const detail::SystemRecord& record) noexcept {
        if (m_is_frozen) {
            WG_LOG_ERROR(LOG_ECS, "System {} was registered after the first world definition", record.id);
            m_has_errors = true;
            return;
        }

        if (record.id.is_null() || !record.function || record.options.parallel > Parallel::Entities) {
            WG_LOG_ERROR(LOG_ECS, "System {} needs a name, a function and a valid parallel level", record.id);
            m_has_errors = true;
            return;
        }

        if (m_system_ids.contains(record.id)) {
            WG_LOG_ERROR(LOG_ECS, "System {} is registered twice", record.id);
            m_has_errors = true;
            return;
        }

        const auto system = static_cast<u32>(m_systems.size());
        detail::push(m_systems, record, WG_ALLOC_META("ecs systems"));
        detail::make_room(m_system_ids, 1, WG_ALLOC_META("ecs system names"));
        m_system_ids.insert(record.id, system);
    }

    bool Registry::check(const TypeKey& key, const TypeTable& table, usize size) noexcept {
        if (m_is_frozen) {
            WG_LOG_ERROR(LOG_ECS, "'{}' was registered after the first world definition", key.name);
        } else if (key.id.is_null()) {
            WG_LOG_ERROR(LOG_ECS, "A registered type has an empty name");
        } else if (table.contains(key.id)) {
            WG_LOG_ERROR(LOG_ECS, "'{}' is registered twice", key.name);
        } else if (size == MAX_TYPES) {
            WG_LOG_ERROR(LOG_ECS, "'{}' exceeds the limit of {} types", key.name, MAX_TYPES);
        } else {
            return true;
        }

        m_has_errors = true;
        return false;
    }

    void Registry::freeze() noexcept {
        if (m_is_frozen) {
            return;
        }

        m_is_frozen = true;
        for (const detail::CompanionRecord& record : m_companions) {
            const ComponentId component = find_component(record.component.id);
            const ComponentId companion = find_component(record.companion.id);
            if (component == INVALID_COMPONENT || companion == INVALID_COMPONENT) {
                WG_LOG_ERROR(
                    LOG_ECS,
                    "'{}' or its companion '{}' is not registered",
                    record.component.name,
                    record.companion.name
                );
                m_has_errors = true;
            } else if (companion != component) {
                m_components[component].info.companions.set(companion);
            }
        }

        for (bool has_changed = true; has_changed;) {
            has_changed = false;
            for (usize i = 0; i < m_components.size(); ++i) {
                TypeMask& companions = m_components[i].info.companions;
                TypeMask  complete   = companions;
                companions.for_each([&](ComponentId companion) {
                    complete.add(m_components[companion].info.companions);
                });
                complete.reset(static_cast<ComponentId>(i));
                has_changed = has_changed || complete != companions;
                companions  = complete;
            }
        }
    }

} // namespace wmoge::ecs
