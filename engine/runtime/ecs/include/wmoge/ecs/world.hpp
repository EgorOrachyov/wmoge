// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/component.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/ecs/entity_batch.hpp>
#include <wmoge/ecs/entity_block.hpp>
#include <wmoge/ecs/storage.hpp>
#include <wmoge/ecs/type_mask.hpp>
#include <wmoge/ecs/world_definition.hpp>

namespace wmoge::ecs {

    namespace detail {

        struct WorldState;

    } // namespace detail

    /** @brief Memory and limits of a world. */
    struct WorldDesc {
        /** @brief Pages of WORLD_PAGE_SIZE aligned to MAX_ALIGNMENT, which several worlds can share. It may grow. */
        PageAllocator& allocator;
        u32            max_entities = 65'536;
    };

    inline constexpr usize WORLD_PAGE_SIZE = detail::CHUNK_SIZE;

    /**
     * @brief Entities, components, world data and messages.
     *
     * All functions need exclusive access and are allowed only while no system runs, for example while loading or
     * between the systems of a list. Debug and Development check this. Functions ignore entities that do not exist.
     */
    class World {
    public:
        WG_ENGINE_API World(const WorldDefinition& definition, const WorldDesc& desc) noexcept;
        WG_ENGINE_API ~World();

        World(const World&)            = delete;
        World& operator=(const World&) = delete;

        /** @brief Return null and log an error if the world is full or has no memory. */
        WG_ENGINE_API Entity create(EntityGroup group = {}) noexcept;
        WG_ENGINE_API void destroy(Entity entity) noexcept;
        WG_ENGINE_API void destroy(Span<const Entity> entities) noexcept;

        /** @brief Create a copy of a prefab. Return its first entity, or null like `create`. */
        WG_ENGINE_API Entity instantiate(const EntityPrefab& prefab, EntityGroup group = {}) noexcept;

        /** @brief Apply the commands that systems recorded after the last `sync` of their list. */
        WG_ENGINE_API void sync() noexcept;

        [[nodiscard]] WG_ENGINE_API bool contains(Entity entity) const noexcept;
        [[nodiscard]] WG_ENGINE_API u32 get_entity_count() const noexcept;
        [[nodiscard]] WG_ENGINE_API u32 get_chunk_count() const noexcept;

        /** @brief Add a component with its companions, or replace its value. */
        template<Component T>
        void add(Entity entity, const T& value = {}) noexcept {
            add(entity, get_component(TYPE_KEY<T>), &value);
        }

        template<Component T>
        void add(Span<const Entity> entities, const T& value = {}) noexcept {
            add(entities, get_component(TYPE_KEY<T>), &value);
        }

        /** @brief Remove a component and the companions that no other component needs. */
        template<Component T>
        void remove(Entity entity) noexcept {
            remove(entity, get_component(TYPE_KEY<T>));
        }

        template<Component T>
        void remove(Span<const Entity> entities) noexcept {
            remove(entities, get_component(TYPE_KEY<T>));
        }

        template<Component T>
        [[nodiscard]] bool has(Entity entity) const noexcept {
            return find(entity, get_component(TYPE_KEY<T>)) != nullptr;
        }

        /** @brief Return a component, or null. Structural changes invalidate it. */
        template<Component T>
        [[nodiscard]] const T* find(Entity entity) const noexcept {
            return static_cast<const T*>(find(entity, get_component(TYPE_KEY<T>)));
        }

        /** @brief Return a mutable component that counts as changed, or null. */
        template<Component T>
        [[nodiscard]] T* edit(Entity entity) noexcept {
            return static_cast<T*>(edit(entity, get_component(TYPE_KEY<T>)));
        }

        template<Message M>
        void send(Entity target, const M& message) noexcept {
            if (target) {
                send_message(target, TYPE_KEY<M>, &message);
            }
        }

        template<Message M>
        void send(Span<const Entity> targets, const M& message) noexcept {
            send_messages(targets, TYPE_KEY<M>, &message);
        }

        /** @brief Send a message without a target. Only receivers without component words get it. */
        template<Message M>
        void send_to_world(const M& message) noexcept {
            send_message({}, TYPE_KEY<M>, &message);
        }

        template<WorldData T>
        [[nodiscard]] T& get_data() noexcept {
            return *static_cast<T*>(find_data(TYPE_KEY<T>));
        }

        template<WorldData T>
        [[nodiscard]] const T& get_data() const noexcept {
            return *static_cast<const T*>(find_data(TYPE_KEY<T>));
        }

        // Access by number and raw memory for tools and scripts.

        /** @brief The value has the size of the component and is copied. Null uses its default. */
        WG_ENGINE_API void add(Entity entity, ComponentId component, const void* value) noexcept;
        WG_ENGINE_API void add(Span<const Entity> entities, ComponentId component, const void* value) noexcept;
        WG_ENGINE_API void remove(Entity entity, ComponentId component) noexcept;
        WG_ENGINE_API void remove(Span<const Entity> entities, ComponentId component) noexcept;

        /** @brief Return the value, or null. A tag gives an address without a value. */
        [[nodiscard]] WG_ENGINE_API const void* find(Entity entity, ComponentId component) const noexcept;
        [[nodiscard]] WG_ENGINE_API void* edit(Entity entity, ComponentId component) noexcept;

        /** @brief Return all components of an entity, or nothing if it does not exist. */
        [[nodiscard]] WG_ENGINE_API TypeMask get_components(Entity entity) const noexcept;

        [[nodiscard]] WG_ENGINE_API EntityGroup create_group() noexcept;

        /** @brief Destroy a group with all its entities by releasing its chunks. The default group cannot be destroyed. */
        WG_ENGINE_API void destroy_group(EntityGroup group) noexcept;
        [[nodiscard]] WG_ENGINE_API bool contains(EntityGroup group) const noexcept;

        /** @brief Return the group of an existing entity. */
        [[nodiscard]] WG_ENGINE_API EntityGroup get_group(Entity entity) const noexcept;
        WG_ENGINE_API void set_group(Entity entity, EntityGroup group) noexcept;

        /**
         * @brief Reserve entities and empty chunks that background tasks can fill.
         *
         * Returns OutOfCapacity if the world is full, OutOfMemory without memory for the chunks and InvalidArgument for
         * unknown components or values of a wrong size.
         */
        [[nodiscard]] WG_ENGINE_API Result<EntityBatch> begin_batch(const EntityBatchDesc& desc) noexcept;

        /**
         * @brief Attach the chunks of a completely filled batch. Its group must still exist.
         *
         * The limit ends the call after the chunk that reaches it. Call again until everything is attached, which
         * returns true and closes the batch.
         */
        WG_ENGINE_API bool commit(EntityBatch& batch, u32 max_entities = 0xffff'ffff) noexcept;

        /**
         * @brief Return the chunks and entities that were not attached. No block may be filled at the same time.
         * Attached entities remain. Destroy their group to remove them.
         */
        WG_ENGINE_API void cancel(EntityBatch& batch) noexcept;

        [[nodiscard]] WG_ENGINE_API const WorldDefinition& get_definition() const noexcept;

        // Used by commands and systems.
        [[nodiscard]] detail::WorldState& get_state() noexcept { return *m_state; }
        [[nodiscard]] const detail::WorldState& get_state() const noexcept { return *m_state; }

    private:
        [[nodiscard]] WG_ENGINE_API ComponentId get_component(const TypeKey& key) const noexcept;
        [[nodiscard]] WG_ENGINE_API void* find_data(const TypeKey& key) const noexcept;
        void close(EntityBatch& batch) noexcept;
        WG_ENGINE_API void send_message(Entity target, const TypeKey& key, const void* message) noexcept;
        WG_ENGINE_API void send_messages(Span<const Entity> targets, const TypeKey& key, const void* message) noexcept;

    private:
        detail::WorldState* m_state = nullptr;
    };

} // namespace wmoge::ecs
