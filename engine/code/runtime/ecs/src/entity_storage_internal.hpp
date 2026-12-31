// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "page_source_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/storage.hpp>
#include <wmoge/ecs/type_mask.hpp>

#include <atomic>

namespace wmoge::ecs::detail {

    class RecordStream;

    /** @brief Chunks of one set of components. The address is stable. */
    struct Archetype {
        explicit Archetype(Allocator& allocator) noexcept
            : columns(allocator),
              chunks(allocator) {}

        ArchetypeLayout   layout;
        Array<Column>     columns;
        Array<ChunkEntry> chunks;
    };

    struct GroupRecord {
        Chunk* first      = nullptr;
        u32    generation = 0;
        bool   is_alive   = false;
    };

    /** @brief One step of a structural change. */
    struct ComponentChange {
        ComponentId component  = INVALID_COMPONENT;
        bool        is_removed = false;
        const void* value      = nullptr; ///< Null uses the default.
    };

    /**
     * @brief Entity table, archetypes, chunks and groups of a world.
     * Only `reserve_entity` and lookups may run at the same time.
     */
    class EntityStorage {
    public:
        EntityStorage(const Registry& registry, PageSource& pages, u32 max_entities) noexcept;
        ~EntityStorage();

        EntityStorage(const EntityStorage&)            = delete;
        EntityStorage& operator=(const EntityStorage&) = delete;

        /** @brief Record the removed values of a component in a stream. */
        void track_removal(ComponentId component, RecordStream& stream) noexcept { m_removals[component] = &stream; }

        // Entities.

        /** @brief Take an identity that does not exist yet. Null if all are in use. Safe on any thread. */
        [[nodiscard]] Entity reserve_entity() noexcept;

        /** @brief Return a reserved identity without a place. */
        void release_entity(Entity entity) noexcept;

        /** @brief Give a reserved entity a place without components. False without memory. */
        [[nodiscard]] bool place(Entity entity, u32 group) noexcept;

        /** @brief Give a reserved entity a place whose components the caller fills. False without memory. */
        [[nodiscard]] bool place_uninitialized(Entity entity, Archetype& archetype, u32 group, u32 version) noexcept;
        void destroy(Entity entity) noexcept;

        /** @brief Apply changes in order. An addition must not follow a removal. False without memory. */
        [[nodiscard]] bool change(Entity entity, Span<const ComponentChange> changes, u32 version) noexcept;

        /** @brief Return the place of an existing entity, or null. */
        [[nodiscard]] const EntitySlot* find(Entity entity) const noexcept {
            if (entity.get_index() >= m_slots.size()) {
                return nullptr;
            }

            const EntitySlot& slot = m_slots[entity.get_index()];
            return slot.chunk && slot.generation == entity.get_generation() ? &slot : nullptr;
        }

        [[nodiscard]] Span<const EntitySlot> get_slots() const noexcept { return m_slots.as_span(); }
        [[nodiscard]] u32 get_entity_count() const noexcept { return m_entity_count; }

        // Archetypes and chunks.
        [[nodiscard]] Archetype& get_archetype(const TypeMask& mask) noexcept;
        [[nodiscard]] Span<Archetype* const> get_archetypes() const noexcept { return m_archetypes.as_span(); }
        [[nodiscard]] Span<Chunk* const> get_chunks() const noexcept { return m_chunks.as_span(); }

        /** @brief Extend a set by all companions. */
        [[nodiscard]] TypeMask complete(const TypeMask& mask) const noexcept;

        /** @brief Return an empty chunk that is not part of the world, or null without memory. */
        [[nodiscard]] Chunk* create_chunk(const ArchetypeLayout& layout) noexcept;
        void release_chunk(Chunk* chunk) noexcept { m_pages.release(chunk); }

        /** @brief Add a filled chunk whose entities are reserved. */
        void attach_chunk(Chunk& chunk, u32 group, u32 version) noexcept;

        // Groups.
        [[nodiscard]] EntityGroup create_group() noexcept;
        void destroy_group(EntityGroup group) noexcept;
        void move_to_group(Entity entity, u32 group) noexcept;

        [[nodiscard]] bool contains(EntityGroup group) const noexcept {
            return group.get_index() < m_groups.size() && m_groups[group.get_index()].is_alive
                   && m_groups[group.get_index()].generation == group.get_generation();
        }

        [[nodiscard]] EntityGroup get_group(u32 index) const noexcept { return {index, m_groups[index].generation}; }

    private:
        void link_chunk(Chunk& chunk, u32 group) noexcept;
        void unlink_chunk(Chunk& chunk) noexcept;
        void open_chunk(Chunk& chunk) noexcept;
        void close_chunk(Chunk& chunk) noexcept;
        void set_count(Chunk& chunk, u32 count) noexcept;

        /** @brief Append an entity with uninitialized components. False without memory. */
        [[nodiscard]] bool add_row(Archetype& archetype, u32 group, Entity entity, EntitySlot& out_slot) noexcept;
        void remove_row(Chunk& chunk, u32 row) noexcept;

        /** @brief Move an entity to another set of components or group. New components get their defaults. */
        [[nodiscard]] bool move(Entity entity, Archetype& archetype, u32 group, u32 version) noexcept;
        void record_removal(ComponentId component, const Chunk& chunk, u32 row) noexcept;
        void settle_reservations() noexcept;

    private:
        const Registry&        m_registry;
        PageSource&            m_pages;
        Allocator&             m_allocator;
        Array<EntitySlot>      m_slots;
        Array<u32>             m_free_slots;
        std::atomic<i64>       m_free_count{0}; ///< Below zero after reserving slots that were never used.
        u32                    m_used_slots   = 0;
        u32                    m_entity_count = 0;
        Array<Archetype*>      m_archetypes;
        HashMap<TypeMask, u32> m_archetype_ids;
        Archetype*             m_last_archetype = nullptr; ///< Speeds up equal changes of many entities.
        Array<Chunk*>          m_chunks;
        Array<GroupRecord>     m_groups;
        Array<u32>             m_free_groups;
        HashMap<u64, Chunk*>   m_open_chunks; ///< First chunk with free rows by archetype and group.
        RecordStream*          m_removals[MAX_TYPES] = {};
    };

    /** @brief Mark a component of an entity as changed. */
    inline void mark_changed(Chunk& chunk, const Column& column, u32 row, u32 version) noexcept {
        chunk.version(column).store(version, std::memory_order_relaxed);
        if (u32* versions = chunk.entity_versions(column)) {
            versions[row] = version;
        }
    }

} // namespace wmoge::ecs::detail
