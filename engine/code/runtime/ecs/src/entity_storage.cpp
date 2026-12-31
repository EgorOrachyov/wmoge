// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "entity_storage_internal.hpp"

#include "growth_internal.hpp"
#include "log_internal.hpp"
#include "record_stream_internal.hpp"

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/assert.hpp>

#include <algorithm>
#include <cstring>
#include <memory>

namespace wmoge::ecs::detail {

    namespace {

        // Lets compilers use aligned vector instructions for every array.
        constexpr u32 COLUMN_ALIGNMENT = 16;

        [[nodiscard]] constexpr u32 align(u32 offset, u32 alignment) noexcept {
            return (offset + alignment - 1) & ~(alignment - 1);
        }

        [[nodiscard]] constexpr u64 get_open_key(u32 archetype, u32 group) noexcept {
            return (u64{archetype} << 32) | group;
        }

        /** @brief Place all arrays for a number of entities and return the bytes they need. */
        [[nodiscard]] u32 place_arrays(
            ArchetypeLayout&            layout,
            Span<Column>                columns,
            Span<const ComponentRecord> components,
            u32                         capacity
        ) noexcept {
            u32 offset           = static_cast<u32>(sizeof(Chunk) + columns.size() * sizeof(std::atomic<u32>));
            offset               = align(offset, COLUMN_ALIGNMENT);
            layout.entity_offset = offset;
            offset += capacity * static_cast<u32>(sizeof(Entity));
            for (Column& column : columns) {
                const ComponentInfo& info = components[column.component].info;
                offset                    = align(offset, (std::max)(info.alignment, COLUMN_ALIGNMENT));
                column.offset             = offset;
                offset += capacity * column.size;
            }

            for (Column& column : columns) {
                if (components[column.component].info.track_changes) {
                    offset                = align(offset, COLUMN_ALIGNMENT);
                    column.version_offset = offset;
                    offset += capacity * static_cast<u32>(sizeof(u32));
                }
            }

            return offset;
        }

    } // namespace

    EntityStorage::EntityStorage(const Registry& registry, PageSource& pages, u32 max_entities) noexcept
        : m_registry(registry),
          m_pages(pages),
          m_allocator(registry.get_allocator()),
          m_slots(m_allocator),
          m_free_slots(m_allocator),
          m_archetypes(m_allocator),
          m_archetype_ids(m_allocator),
          m_chunks(m_allocator),
          m_groups(m_allocator),
          m_free_groups(m_allocator),
          m_open_chunks(m_allocator) {
        m_slots.reserve(max_entities, WG_ALLOC_META("ecs entity table"));
        m_slots.resize(max_entities);
        m_free_slots.reserve(max_entities, WG_ALLOC_META("ecs free entities"));
        m_free_slots.resize(max_entities);
        push(m_groups, GroupRecord{.is_alive = true}, WG_ALLOC_META("ecs groups"));
    }

    EntityStorage::~EntityStorage() {
        for (Chunk* chunk : m_chunks) {
            m_pages.release(chunk);
        }

        for (Archetype* archetype : m_archetypes) {
            std::destroy_at(archetype);
            m_allocator.deallocate(archetype);
        }
    }

    Entity EntityStorage::reserve_entity() noexcept {
        const i64 count = m_free_count.fetch_sub(1, std::memory_order_relaxed);
        const i64 index = count > 0 ? i64{m_free_slots[static_cast<usize>(count - 1)]} : m_used_slots - count;
        if (index >= static_cast<i64>(m_slots.size())) {
            return {};
        }

        return {static_cast<u32>(index), m_slots[static_cast<usize>(index)].generation};
    }

    void EntityStorage::release_entity(Entity entity) noexcept {
        settle_reservations();
        EntitySlot& slot = m_slots[entity.get_index()];
        slot.chunk       = nullptr;
        slot.generation  = slot.generation + 1 ? slot.generation + 1 : 1;

        const i64 count                         = m_free_count.load(std::memory_order_relaxed);
        m_free_slots[static_cast<usize>(count)] = entity.get_index();
        m_free_count.store(count + 1, std::memory_order_relaxed);
    }

    void EntityStorage::settle_reservations() noexcept {
        const i64 count = m_free_count.load(std::memory_order_relaxed);
        if (count < 0) {
            const i64 used = (std::min)(m_used_slots - count, static_cast<i64>(m_slots.size()));
            m_used_slots   = static_cast<u32>(used);
            m_free_count.store(0, std::memory_order_relaxed);
        }
    }

    bool EntityStorage::place(Entity entity, u32 group) noexcept {
        return place_uninitialized(entity, get_archetype({}), group, 0);
    }

    bool EntityStorage::place_uninitialized(Entity entity, Archetype& archetype, u32 group, u32 version) noexcept {
        EntitySlot& slot = m_slots[entity.get_index()];
        WG_ASSERT(!slot.chunk && slot.generation == entity.get_generation());
        if (!add_row(archetype, group, entity, slot)) {
            return false;
        }

        for (const Column& column : archetype.columns) {
            mark_changed(*slot.chunk, column, slot.row, version);
        }

        ++m_entity_count;
        return true;
    }

    void EntityStorage::destroy(Entity entity) noexcept {
        const EntitySlot* slot = find(entity);
        if (!slot) {
            return;
        }

        Chunk& chunk = *slot->chunk;
        for (u32 i = 0; i < chunk.layout->column_count; ++i) {
            record_removal(chunk.layout->columns[i].component, chunk, slot->row);
        }

        remove_row(chunk, slot->row);
        release_entity(entity);
        --m_entity_count;
    }

    bool EntityStorage::change(Entity entity, Span<const ComponentChange> changes, u32 version) noexcept {
        const EntitySlot* slot = find(entity);
        if (!slot) {
            return true;
        }

        const Span<const ComponentRecord> components = m_registry.get_components();
        const TypeMask&                   current    = slot->chunk->layout->mask;
        TypeMask                          mask       = current;
        for (const ComponentChange& change : changes) {
            if (change.is_removed) {
                if (mask.contains(change.component)) {
                    mask.reset(change.component);
                    mask.remove(components[change.component].info.companions);
                }
            } else {
                mask.set(change.component);
            }
        }

        // Puts companions back that another component still needs.
        mask = complete(mask);
        if (mask != current && !move(entity, get_archetype(mask), slot->chunk->group, version)) {
            return false;
        }

        Chunk& chunk = *slot->chunk;
        for (const ComponentChange& change : changes) {
            const Column* column = change.is_removed ? nullptr : chunk.find_column(change.component);
            if (!column) {
                continue;
            }

            byte* value = chunk.data() + column->offset + usize{slot->row} * column->size;
            if (column->size && change.value) {
                std::memcpy(value, change.value, column->size);
            } else if (column->size) {
                components[change.component].construct(value, 1);
            }

            mark_changed(chunk, *column, slot->row, version);
        }

        return true;
    }

    Archetype& EntityStorage::get_archetype(const TypeMask& mask) noexcept {
        if (m_last_archetype && m_last_archetype->layout.mask == mask) {
            return *m_last_archetype;
        }

        if (const u32* index = m_archetype_ids.find(mask)) {
            m_last_archetype = m_archetypes[*index];
            return *m_last_archetype;
        }

        const u32 count = mask.count();
        WG_VERIFY(count < NO_COLUMN, "An entity has too many components");
        void* storage   = m_allocator.allocate(sizeof(Archetype), alignof(Archetype), WG_ALLOC_META("ecs archetype"));
        auto* archetype = std::construct_at(static_cast<Archetype*>(storage), m_allocator);

        ArchetypeLayout& layout = archetype->layout;
        layout.mask             = mask;
        layout.index            = static_cast<u32>(m_archetypes.size());
        layout.column_count     = count;
        std::fill_n(layout.column_of, MAX_TYPES, NO_COLUMN);
        u32 row_size = sizeof(Entity);
        if (count) {
            archetype->columns.reserve(count, WG_ALLOC_META("ecs archetype columns"));
        }

        const Span<const ComponentRecord> components = m_registry.get_components();
        mask.for_each([&](ComponentId component) {
            const ComponentInfo& info   = components[component].info;
            layout.column_of[component] = static_cast<u8>(archetype->columns.size());
            archetype->columns.push_back({.component = component, .size = info.size});
            row_size += info.size + (info.track_changes ? static_cast<u32>(sizeof(u32)) : 0);
        });
        layout.columns  = archetype->columns.data();
        layout.capacity = CHUNK_SIZE / row_size;
        while (layout.capacity
               && place_arrays(layout, archetype->columns.as_span(), components, layout.capacity) > CHUNK_SIZE) {
            --layout.capacity;
        }

        WG_VERIFY(layout.capacity, "The components of an entity do not fit into a chunk");
        push(m_archetypes, archetype, WG_ALLOC_META("ecs archetypes"));
        make_room(m_archetype_ids, 1, WG_ALLOC_META("ecs archetype table"));
        m_archetype_ids.insert(mask, layout.index);
        m_last_archetype = archetype;
        return *archetype;
    }

    TypeMask EntityStorage::complete(const TypeMask& mask) const noexcept {
        TypeMask result = mask;
        mask.for_each([&](ComponentId component) { result.add(m_registry.get_component_info(component).companions); });
        return result;
    }

    Chunk* EntityStorage::create_chunk(const ArchetypeLayout& layout) noexcept {
        byte* page = m_pages.try_acquire();
        if (!page) {
            return nullptr;
        }

        auto* chunk   = std::construct_at(reinterpret_cast<Chunk*>(page));
        chunk->layout = &layout;
        std::uninitialized_value_construct_n(chunk->versions(), layout.column_count);
        return chunk;
    }

    void EntityStorage::attach_chunk(Chunk& chunk, u32 group, u32 version) noexcept {
        for (u32 row = 0; row < chunk.count; ++row) {
            const Entity entity = chunk.entities()[row];
            EntitySlot&  slot   = m_slots[entity.get_index()];
            WG_ASSERT(!slot.chunk && slot.generation == entity.get_generation());
            slot.chunk = &chunk;
            slot.row   = row;
        }

        for (u32 i = 0; i < chunk.layout->column_count; ++i) {
            const Column& column = chunk.layout->columns[i];
            chunk.version(column).store(version, std::memory_order_relaxed);
            if (u32* versions = chunk.entity_versions(column)) {
                std::fill_n(versions, chunk.count, version);
            }
        }

        m_entity_count += chunk.count;
        link_chunk(chunk, group);
        if (chunk.count < chunk.layout->capacity) {
            open_chunk(chunk);
        }
    }

    EntityGroup EntityStorage::create_group() noexcept {
        if (!m_free_groups.empty()) {
            const u32 index = m_free_groups.back();
            m_free_groups.pop_back();
            m_groups[index].is_alive = true;
            return get_group(index);
        }

        const auto index = static_cast<u32>(m_groups.size());
        push(m_groups, GroupRecord{.is_alive = true}, WG_ALLOC_META("ecs groups"));
        return get_group(index);
    }

    void EntityStorage::destroy_group(EntityGroup group) noexcept {
        GroupRecord& record = m_groups[group.get_index()];
        while (Chunk* chunk = record.first) {
            for (u32 i = 0; i < chunk->layout->column_count; ++i) {
                const ComponentId component = chunk->layout->columns[i].component;
                for (u32 row = 0; m_removals[component] && row < chunk->count; ++row) {
                    record_removal(component, *chunk, row);
                }
            }

            for (u32 row = 0; row < chunk->count; ++row) {
                release_entity(chunk->entities()[row]);
            }

            m_entity_count -= chunk->count;
            unlink_chunk(*chunk);
            m_pages.release(chunk);
        }

        record.is_alive = false;
        ++record.generation;
        push(m_free_groups, group.get_index(), WG_ALLOC_META("ecs free groups"));
    }

    void EntityStorage::move_to_group(Entity entity, u32 group) noexcept {
        const EntitySlot& slot = m_slots[entity.get_index()];
        if (slot.chunk->group != group) {
            Archetype& archetype = *m_archetypes[slot.chunk->layout->index];
            WG_VERIFY(move(entity, archetype, group, 0), "A world ran out of memory for chunks");
        }
    }

    void EntityStorage::link_chunk(Chunk& chunk, u32 group) noexcept {
        Archetype& archetype = *m_archetypes[chunk.layout->index];
        chunk.group          = group;
        chunk.index          = static_cast<u32>(m_chunks.size());
        chunk.entry          = static_cast<u32>(archetype.chunks.size());
        push(m_chunks, &chunk, WG_ALLOC_META("ecs chunks"));
        push(archetype.chunks, ChunkEntry{&chunk, chunk.count}, WG_ALLOC_META("ecs archetype chunks"));

        Chunk*& first        = m_groups[group].first;
        chunk.previous_group = nullptr;
        chunk.next_group     = first;
        if (first) {
            first->previous_group = &chunk;
        }

        first = &chunk;
    }

    void EntityStorage::unlink_chunk(Chunk& chunk) noexcept {
        if (chunk.is_open) {
            close_chunk(chunk);
        }

        if (chunk.previous_group) {
            chunk.previous_group->next_group = chunk.next_group;
        } else {
            m_groups[chunk.group].first = chunk.next_group;
        }

        if (chunk.next_group) {
            chunk.next_group->previous_group = chunk.previous_group;
        }

        Array<ChunkEntry>& entries  = m_archetypes[chunk.layout->index]->chunks;
        entries.back().chunk->entry = chunk.entry;
        entries.remove_swap(chunk.entry);
        m_chunks.back()->index = chunk.index;
        m_chunks.remove_swap(chunk.index);
    }

    void EntityStorage::open_chunk(Chunk& chunk) noexcept {
        const u64 key = get_open_key(chunk.layout->index, chunk.group);
        make_room(m_open_chunks, 1, WG_ALLOC_META("ecs open chunks"));
        Chunk*& first       = *m_open_chunks.try_emplace(key, nullptr).value;
        chunk.is_open       = true;
        chunk.previous_open = nullptr;
        chunk.next_open     = first;
        if (first) {
            first->previous_open = &chunk;
        }

        first = &chunk;
    }

    void EntityStorage::close_chunk(Chunk& chunk) noexcept {
        if (chunk.next_open) {
            chunk.next_open->previous_open = chunk.previous_open;
        }

        if (chunk.previous_open) {
            chunk.previous_open->next_open = chunk.next_open;
        } else {
            const u64 key = get_open_key(chunk.layout->index, chunk.group);
            if (chunk.next_open) {
                *m_open_chunks.find(key) = chunk.next_open;
            } else {
                m_open_chunks.remove(key);
            }
        }

        chunk.is_open = false;
    }

    void EntityStorage::set_count(Chunk& chunk, u32 count) noexcept {
        chunk.count                                                  = count;
        m_archetypes[chunk.layout->index]->chunks[chunk.entry].count = count;
    }

    bool EntityStorage::add_row(Archetype& archetype, u32 group, Entity entity, EntitySlot& out_slot) noexcept {
        Chunk* const* open  = m_open_chunks.find(get_open_key(archetype.layout.index, group));
        Chunk*        chunk = open ? *open : nullptr;
        if (!chunk) {
            chunk = create_chunk(archetype.layout);
            if (!chunk) {
                return false;
            }

            link_chunk(*chunk, group);
            open_chunk(*chunk);
        }

        const u32 row          = chunk->count;
        chunk->entities()[row] = entity;
        out_slot.chunk         = chunk;
        out_slot.row           = row;
        set_count(*chunk, row + 1);
        if (chunk->count == archetype.layout.capacity) {
            close_chunk(*chunk);
        }

        return true;
    }

    void EntityStorage::remove_row(Chunk& chunk, u32 row) noexcept {
        const u32 last = chunk.count - 1;
        if (row != last) {
            const Entity moved    = chunk.entities()[last];
            chunk.entities()[row] = moved;
            for (u32 i = 0; i < chunk.layout->column_count; ++i) {
                const Column& column = chunk.layout->columns[i];
                byte*         values = chunk.data() + column.offset;
                if (column.size) {
                    std::memcpy(values + usize{row} * column.size, values + usize{last} * column.size, column.size);
                }

                if (u32* versions = chunk.entity_versions(column)) {
                    versions[row] = versions[last];
                }
            }

            m_slots[moved.get_index()].row = row;
        }

        if (!last) {
            unlink_chunk(chunk);
            m_pages.release(&chunk);
            return;
        }

        set_count(chunk, last);
        if (!chunk.is_open) {
            open_chunk(chunk);
        }
    }

    bool EntityStorage::move(Entity entity, Archetype& archetype, u32 group, u32 version) noexcept {
        EntitySlot& slot       = m_slots[entity.get_index()];
        Chunk&      source     = *slot.chunk;
        const u32   source_row = slot.row;
        if (!add_row(archetype, group, entity, slot)) {
            return false;
        }

        Chunk&    target = *slot.chunk;
        const u32 row    = slot.row;
        for (u32 i = 0; i < archetype.layout.column_count; ++i) {
            const Column& column = archetype.layout.columns[i];
            byte*         value  = target.data() + column.offset + usize{row} * column.size;
            const Column* origin = source.find_column(column.component);
            if (!origin) {
                if (column.size) {
                    m_registry.get_components()[column.component].construct(value, 1);
                }

                mark_changed(target, column, row, version);
                continue;
            }

            if (column.size) {
                std::memcpy(value, source.data() + origin->offset + usize{source_row} * column.size, column.size);
            }

            // Readers that have not seen a change of the source must find it in the new chunk.
            const u32         source_version = source.version(*origin).load(std::memory_order_relaxed);
            std::atomic<u32>& target_version = target.version(column);
            if (target.count == 1 || is_newer(source_version, target_version.load(std::memory_order_relaxed))) {
                target_version.store(source_version, std::memory_order_relaxed);
            }

            if (u32* versions = target.entity_versions(column)) {
                versions[row] = source.entity_versions(*origin)[source_row];
            }
        }

        if (source.layout != &archetype.layout) {
            for (u32 i = 0; i < source.layout->column_count; ++i) {
                const ComponentId component = source.layout->columns[i].component;
                if (!archetype.layout.mask.contains(component)) {
                    record_removal(component, source, source_row);
                }
            }
        }

        remove_row(source, source_row);
        return true;
    }

    void EntityStorage::record_removal(ComponentId component, const Chunk& chunk, u32 row) noexcept {
        if (RecordStream* stream = m_removals[component]) {
            Chunk&        source = const_cast<Chunk&>(chunk);
            const Column& column = *source.find_column(component);
            stream->append(source.entities()[row], source.data() + column.offset + usize{row} * column.size);
        }
    }

} // namespace wmoge::ecs::detail
