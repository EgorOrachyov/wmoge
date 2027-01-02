// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/component.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/ecs/entity_block.hpp>
#include <wmoge/ecs/type_mask.hpp>

namespace wmoge::ecs {

    class World;

    namespace detail {

        struct CommandPage;

        /** @brief Recorded commands in the order of recording. */
        struct CommandList {
            CommandPage* first = nullptr;
            CommandPage* last  = nullptr;
        };

    } // namespace detail

    /**
     * @brief Records structural changes, which the next `sync` applies in the order of systems and batches.
     * Commands for entities that no longer exist, or for a destroyed group, do nothing. Versions for many entities are
     * fastest if the entities are in the order of their chunk, as in ChunkView::get_entities.
     */
    class Commands {
    public:
        Commands(World& world, detail::CommandList& list) noexcept
            : m_world(world),
              m_list(list) {}

        Commands(const Commands&)            = delete;
        Commands& operator=(const Commands&) = delete;

        /** @brief Reserve an entity for further commands. Null if the world is full. Queries see it after `sync`. */
        WG_ENGINE_API Entity create(EntityGroup group = {}) noexcept;
        WG_ENGINE_API void destroy(Entity entity) noexcept;
        WG_ENGINE_API void destroy(Span<const Entity> entities) noexcept;

        /** @brief Add a component with its companions, or replace its value. */
        template<Component T>
        void add(Entity entity, const T& value = {}) noexcept {
            add(entity, find_component(TYPE_KEY<T>), &value);
        }

        template<Component T>
        void add(Span<const Entity> entities, const T& value = {}) noexcept {
            add(entities, find_component(TYPE_KEY<T>), &value);
        }

        /** @brief Remove a component and the companions that no other component needs. */
        template<Component T>
        void remove(Entity entity) noexcept {
            remove(entity, find_component(TYPE_KEY<T>));
        }

        template<Component T>
        void remove(Span<const Entity> entities) noexcept {
            remove(entities, find_component(TYPE_KEY<T>));
        }

        /**
         * @brief Create a copy of the prefab and return its first entity for further commands.
         * The value replaces that component of the entity. Null if the world is full. The prefab must stay valid until
         * `sync`.
         */
        template<Component T>
        Entity instantiate(const EntityPrefab& prefab, const T& value, EntityGroup group = {}) noexcept {
            return instantiate_one(prefab, group, find_component(TYPE_KEY<T>), &value);
        }

        /**
         * @brief Create one copy of the prefab per value, which replaces that component of the first entity.
         * The prefab must stay valid until `sync`.
         */
        template<Component T>
        void instantiate(const EntityPrefab& prefab, Span<const T> values, EntityGroup group = {}) noexcept {
            const ComponentId component = find_component(TYPE_KEY<T>);
            for (const T& value : values) {
                instantiate(prefab, group, component, &value);
            }
        }

        /** @brief The value has the size of the component and is copied. Null uses its default. */
        WG_ENGINE_API void add(Entity entity, ComponentId component, const void* value) noexcept;
        WG_ENGINE_API void add(Span<const Entity> entities, ComponentId component, const void* value) noexcept;
        WG_ENGINE_API void remove(Entity entity, ComponentId component) noexcept;
        WG_ENGINE_API void remove(Span<const Entity> entities, ComponentId component) noexcept;

    private:
        [[nodiscard]] WG_ENGINE_API ComponentId find_component(const TypeKey& key) const noexcept;
        WG_ENGINE_API Entity instantiate_one(
            const EntityPrefab& prefab,
            EntityGroup         group,
            ComponentId         component,
            const void*         value
        ) noexcept;
        WG_ENGINE_API void
        instantiate(const EntityPrefab& prefab, EntityGroup group, ComponentId component, const void* value) noexcept;

    private:
        World&               m_world;
        detail::CommandList& m_list;
    };

} // namespace wmoge::ecs
