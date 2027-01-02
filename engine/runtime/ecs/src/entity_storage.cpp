// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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
        const EntitySlot& slot = m_slots[entity.get_index()];
        WG_ASSERT(!slot.chunk && slot.generation == entity.get_generation());
        if (!add_rows(archetype, group, {&entity, 1})) {
            return false;
        }

        for (const Column& column : archetype.columns) {
            mark_changed(*slot.chunk, column, {slot.row, 1}, version);
        }

        ++m_entity_count;
        return true;
    }

    void EntityStorage::destroy(Span<const Entity> entities) noexcept {
        while (!entities.empty()) {
            const u32 count = get_run_length(entities);
            if (!count) {
                entities = entities.subspan(1);
                continue;
            }

            const EntitySlot slot = *find(entities.front());
            const RowRange   rows{slot.row, count};
            for (u32 i = 0; i < slot.chunk->layout->column_count; ++i) {
                record_removals(slot.chunk->layout->columns[i].component, *slot.chunk, rows);
            }

            for (const Entity entity : entities.first(count)) {
                release_entity(entity);
            }

            remove_rows(*slot.chunk, rows);
            m_entity_count -= count;
            entities = entities.subspan(count);
        }
    }

    bool EntityStorage::change(Span<const Entity> entities, Span<const ComponentChange> changes, u32 version) noexcept {
        const Span<const ComponentRecord> components = m_registry.get_components();
        while (!entities.empty()) {
            const u32 count = get_run_length(entities);
            if (!count) {
                entities = entities.subspan(1);
                continue;
            }

            const EntitySlot slot    = *find(entities.front());
            const TypeMask&  current = slot.chunk->layout->mask;
            TypeMask         mask    = current;
            for (const ComponentChange& change : changes) {
                if (!change.is_removed) {
                    mask.set(change.component);
                } else if (mask.contains(change.component)) {
                    mask.reset(change.component);
                    mask.remove(components[change.component].info.companions);
                }
            }

            // Puts companions back that another component still needs.
            mask = complete(mask);
            if (mask == current) {
                apply_changes(*slot.chunk, {slot.row, count}, changes, version);
            } else {
                if (!move(*slot.chunk, {slot.row, count}, get_archetype(mask), slot.chunk->group, version)) {
                    return false;
                }

                // The new rows can be spread over several chunks.
                for (Span<const Entity> moved = entities.first(count); !moved.empty();) {
                    const EntitySlot& target = *find(moved.front());
                    const RowRange    rows{target.row, get_run_length(moved)};
                    apply_changes(*target.chunk, rows, changes, version);
                    moved = moved.subspan(rows.count);
                }
            }

            entities = entities.subspan(count);
        }

        return true;
    }

    void EntityStorage::apply_changes(
        Chunk&                      chunk,
        const RowRange&             rows,
        Span<const ComponentChange> changes,
        u32                         version
    ) noexcept {
        for (const ComponentChange& change : changes) {
            const Column* column = change.is_removed ? nullptr : chunk.find_column(change.component);
            if (!column) {
                continue;
            }

            byte* values = chunk.data() + column->offset + usize{rows.first} * column->size;
            if (column->size && change.value) {
                for (u32 i = 0; i < rows.count; ++i) {
                    std::memcpy(values + usize{i} * column->size, change.value, column->size);
                }
            } else if (column->size) {
                m_registry.get_components()[change.component].construct(values, rows.count);
            }

            mark_changed(chunk, *column, rows, version);
        }
    }

    u32 EntityStorage::get_run_length(Span<const Entity> entities) const noexcept {
        const EntitySlot* first = find(entities.front());
        if (!first) {
            return 0;
        }

        // Rows of a chunk hold different entities, so comparing them also checks the generation.
        const Entity* const rows  = first->chunk->entities() + first->row;
        const usize         limit = (std::min)(entities.size(), usize{first->chunk->count - first->row});
        u32                 count = 1;
        while (count < limit && entities[count] == rows[count]) {
            ++count;
        }

        return count;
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
                record_removals(chunk->layout->columns[i].component, *chunk, {0, chunk->count});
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
        const EntitySlot slot = m_slots[entity.get_index()];
        if (slot.chunk->group != group) {
            Archetype& archetype = *m_archetypes[slot.chunk->layout->index];
            WG_VERIFY(move(*slot.chunk, {slot.row, 1}, archetype, group, 0), "A world ran out of memory for chunks");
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

    u32 EntityStorage::add_rows(Archetype& archetype, u32 group, Span<const Entity> entities) noexcept {
        Chunk* const* open  = m_open_chunks.find(get_open_key(archetype.layout.index, group));
        Chunk*        chunk = open ? *open : nullptr;
        if (!chunk) {
            chunk = create_chunk(archetype.layout);
            if (!chunk) {
                return 0;
            }

            link_chunk(*chunk, group);
            open_chunk(*chunk);
        }

        const u32 first = chunk->count;
        const u32 count = static_cast<u32>((std::min)(entities.size(), usize{archetype.layout.capacity - first}));
        std::memcpy(chunk->entities() + first, entities.data(), usize{count} * sizeof(Entity));
        for (u32 i = 0; i < count; ++i) {
            EntitySlot& slot = m_slots[entities[i].get_index()];
            slot.chunk       = chunk;
            slot.row         = first + i;
        }

        set_count(*chunk, first + count);
        if (chunk->count == archetype.layout.capacity) {
            close_chunk(*chunk);
        }

        return count;
    }

    void EntityStorage::remove_rows(Chunk& chunk, const RowRange& rows) noexcept {
        const u32 remaining = chunk.count - rows.count;
        if (!remaining) {
            unlink_chunk(chunk);
            m_pages.release(&chunk);
            return;
        }

        const u32 source = (std::max)(rows.first + rows.count, remaining);
        const u32 count  = chunk.count - source;
        if (count) {
            Entity* const entities = chunk.entities();
            std::memcpy(entities + rows.first, entities + source, usize{count} * sizeof(Entity));
            for (u32 i = 0; i < chunk.layout->column_count; ++i) {
                const Column& column = chunk.layout->columns[i];
                byte*         values = chunk.data() + column.offset;
                if (column.size) {
                    std::memcpy(
                        values + usize{rows.first} * column.size,
                        values + usize{source} * column.size,
                        usize{count} * column.size
                    );
                }

                if (u32* versions = chunk.entity_versions(column)) {
                    std::memcpy(versions + rows.first, versions + source, usize{count} * sizeof(u32));
                }
            }

            for (u32 row = rows.first; row < rows.first + count; ++row) {
                m_slots[entities[row].get_index()].row = row;
            }
        }

        set_count(chunk, remaining);
        if (!chunk.is_open) {
            open_chunk(chunk);
        }
    }

    bool
    EntityStorage::move(Chunk& source, const RowRange& rows, Archetype& archetype, u32 group, u32 version) noexcept {
        u32 done = 0;
        while (done < rows.count) {
            const Span<const Entity> entities(source.entities() + rows.first + done, rows.count - done);
            const u32                count = add_rows(archetype, group, entities);
            if (!count) {
                break;
            }

            const EntitySlot& slot   = m_slots[entities.front().get_index()];
            Chunk&            target = *slot.chunk;
            const RowRange    added{slot.row, count};
            const usize       source_row = usize{rows.first} + done;
            for (u32 i = 0; i < archetype.layout.column_count; ++i) {
                const Column& column = archetype.layout.columns[i];
                byte*         values = target.data() + column.offset + usize{added.first} * column.size;
                const Column* origin = source.find_column(column.component);
                if (!origin) {
                    if (column.size) {
                        m_registry.get_components()[column.component].construct(values, count);
                    }

                    mark_changed(target, column, added, version);
                    continue;
                }

                if (column.size) {
                    std::memcpy(
                        values,
                        source.data() + origin->offset + source_row * column.size,
                        usize{count} * column.size
                    );
                }

                // Readers that have not seen a change of the source must find it in the new chunk.
                const u32         source_version = source.version(*origin).load(std::memory_order_relaxed);
                std::atomic<u32>& target_version = target.version(column);
                if (!added.first || is_newer(source_version, target_version.load(std::memory_order_relaxed))) {
                    target_version.store(source_version, std::memory_order_relaxed);
                }

                if (u32* versions = target.entity_versions(column)) {
                    std::memcpy(
                        versions + added.first,
                        source.entity_versions(*origin) + source_row,
                        usize{count} * sizeof(u32)
                    );
                }
            }

            done += count;
        }

        if (!done) {
            return false;
        }

        if (source.layout != &archetype.layout) {
            for (u32 i = 0; i < source.layout->column_count; ++i) {
                const ComponentId component = source.layout->columns[i].component;
                if (!archetype.layout.mask.contains(component)) {
                    record_removals(component, source, {rows.first, done});
                }
            }
        }

        remove_rows(source, {rows.first, done});
        return done == rows.count;
    }

    void EntityStorage::record_removals(ComponentId component, Chunk& chunk, const RowRange& rows) noexcept {
        if (RecordStream* stream = m_removals[component]) {
            const Column& column = *chunk.find_column(component);
            for (u32 row = rows.first; row < rows.first + rows.count; ++row) {
                stream->append(chunk.entities()[row], chunk.data() + column.offset + usize{row} * column.size);
            }
        }
    }

} // namespace wmoge::ecs::detail
