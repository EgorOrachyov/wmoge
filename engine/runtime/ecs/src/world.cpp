// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/world.hpp>

#include "growth_internal.hpp"
#include "log_internal.hpp"
#include "world_state_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <memory>

namespace wmoge::ecs {

    namespace {

        template<typename T, typename... Args>
        [[nodiscard]] T* create_object(Allocator& allocator, AllocationMeta meta, Args&&... args) noexcept {
            return std::construct_at(
                static_cast<T*>(allocator.allocate(sizeof(T), alignof(T), meta)),
                std::forward<Args>(args)...
            );
        }

        template<typename T>
        void destroy_object(Allocator& allocator, T* object) noexcept {
            std::destroy_at(object);
            allocator.deallocate(object);
        }

        void check_exclusive([[maybe_unused]] const detail::WorldState& state) noexcept {
            WG_ASSERT(
                state.active_systems.load(std::memory_order_relaxed) == 0,
                "A world was changed or read directly while its systems run"
            );
        }

    } // namespace

    namespace detail {

        WorldState::WorldState(World& owner, const WorldDefinition& world_definition, const WorldDesc& desc) noexcept
            : world(owner),
              definition(world_definition),
              allocator(registry().get_allocator()),
              pages(desc.allocator),
              storage(registry(), pages, desc.max_entities),
              data(allocator),
              streams(allocator),
              nodes(allocator),
              pending_commands(allocator),
              new_entities(allocator) {
            const Span<const StreamRecord> layouts = definition.get_streams();
            if (!layouts.empty()) {
                streams.reserve(layouts.size(), WG_ALLOC_META("ecs streams"));
            }

            for (const StreamRecord& layout : layouts) {
                streams.push_back(
                    create_object<RecordStream>(allocator, WG_ALLOC_META("ecs stream"), allocator, pages, layout)
                );
            }

            for (u32 i = 0; i < registry().get_component_count(); ++i) {
                const TypeIndex stream = definition.get_removal_stream(static_cast<ComponentId>(i));
                if (stream != INVALID_TYPE) {
                    storage.track_removal(static_cast<ComponentId>(i), *streams[stream]);
                }
            }

            for (const NodeRecord& node : definition.get_nodes()) {
                auto* state = create_object<NodeState>(allocator, WG_ALLOC_META("ecs system state"), allocator);
                push(nodes, state, WG_ALLOC_META("ecs system states"));
                if (const usize count = definition.get_types(node).size()) {
                    state->cursors.reserve(count, WG_ALLOC_META("ecs cursors"));
                    state->cursors.resize(count);
                }

                for (usize i = 0; i < state->cursors.size(); ++i) {
                    if (is_reader(node.system->accesses[i].kind)) {
                        streams[definition.get_types(node)[i]]->add_reader(state->cursors[i]);
                    }
                }
            }

            for (const WorldDataRecord& record : registry().get_world_data()) {
                void* object = allocator.allocate(record.size, record.alignment, WG_ALLOC_META("ecs world data"));
                record.construct(object, allocator);
                push(data, object, WG_ALLOC_META("ecs world data table"));
            }
        }

        WorldState::~WorldState() {
            const Span<const WorldDataRecord> records = registry().get_world_data();
            for (usize i = data.size(); i-- > 0;) {
                records[i].destroy(data[i]);
                allocator.deallocate(data[i]);
            }

            for (PendingCommands& pending : pending_commands) {
                release_commands(pending.list);
            }

            for (NodeState* node : nodes) {
                destroy_object(allocator, node);
            }

            for (RecordStream* stream : streams) {
                destroy_object(allocator, stream);
            }
        }

        void WorldState::release_commands(CommandList& list) noexcept {
            while (list.first) {
                CommandPage* page = list.first;
                list.first        = page->next;
                pages.release(page);
            }

            list = {};
        }

        void WorldState::report_full() noexcept {
            if (!is_full.exchange(true, std::memory_order_relaxed)) {
                WG_LOG_ERROR(LOG_ECS, "The world has no room for more than {} entities", storage.get_slots().size());
            }
        }

        Entity WorldState::instantiate(
            const EntityPrefab& prefab,
            EntityGroup         group,
            ComponentId         component,
            const void*         value,
            Entity              root
        ) noexcept {
            u32 count = 0;
            if (!storage.contains(group) || !check_blocks(registry(), prefab.blocks, count) || !count) {
                if (root) {
                    storage.release_entity(root);
                }

                return {};
            }

            new_entities.clear();
            make_room(new_entities, count, WG_ALLOC_META("ecs prefab entities"));
            if (root) {
                new_entities.push_back(root);
            }

            while (new_entities.size() < count) {
                const Entity entity = storage.reserve_entity();
                if (!entity) {
                    report_full();
                    for (const Entity reserved : new_entities) {
                        storage.release_entity(reserved);
                    }

                    return {};
                }

                new_entities.push_back(entity);
            }

            const u32 version = get_change_version();
            u32       next    = 0;
            for (const EntityBlock& block : prefab.blocks) {
                Archetype& archetype = storage.get_archetype(storage.complete(get_mask(registry(), block)));
                for (u32 i = 0; i < block.entity_count; ++i, ++next) {
                    WG_VERIFY(
                        storage.place_uninitialized(new_entities[next], archetype, group.get_index(), version),
                        "A world ran out of memory for chunks"
                    );
                    const EntitySlot& slot   = *storage.find(new_entities[next]);
                    const Status      status = copy_block(
                        registry(),
                        block,
                        i,
                        1,
                        *slot.chunk,
                        slot.row,
                        new_entities.as_span(),
                        prefab.asset_handles
                    );
                    WG_VERIFY(status, "A prefab refers to an entity or asset that does not exist");
                }
            }

            if (component != INVALID_COMPONENT) {
                const ComponentChange change{.component = component, .value = value};
                WG_VERIFY(
                    storage.change({new_entities.data(), 1}, {&change, 1}, version),
                    "A world ran out of memory for chunks"
                );
            }

            return new_entities[0];
        }

        void WorldState::sync() noexcept {
            WG_PROFILE_SCOPE("ecs sync");
            is_full.store(false, std::memory_order_relaxed);
            std::sort(
                pending_commands.begin(),
                pending_commands.end(),
                [](const PendingCommands& left, const PendingCommands& right) { return left.order < right.order; }
            );
            for (PendingCommands& pending : pending_commands) {
                apply(pending.list);
                release_commands(pending.list);
            }

            pending_commands.clear();
        }

        Span<const Entity> WorldState::get_entities(const CommandRecord& record) const noexcept {
            const u32   value_size = record.has_value ? registry().get_component_info(record.component).size : 0;
            const u32   offset     = static_cast<u32>(sizeof(CommandRecord)) + get_value_space(value_size);
            const auto* entities   = reinterpret_cast<const Entity*>(reinterpret_cast<const byte*>(&record) + offset);
            return {entities, (record.size - offset) / sizeof(Entity)};
        }

        void WorldState::apply(CommandList& list) noexcept {
            const u32 version = get_change_version();

            // Changes of the same entity are combined, so it moves only once.
            FixedArray<ComponentChange, 64> changes;
            Entity                          changed;
            const auto                      flush = [&] {
                if (!changes.empty()) {
                    WG_VERIFY(
                        storage.change({&changed, 1}, changes.as_span(), version),
                        "A world ran out of memory for chunks"
                    );
                    changes.clear();
                }
            };

            for (CommandPage* page = list.first; page; page = page->next) {
                for (u32 offset = 0; offset < page->size;) {
                    const byte* command = page->data() + offset;
                    const auto& record  = *reinterpret_cast<const CommandRecord*>(command);
                    const void* value   = record.has_value ? command + sizeof(CommandRecord) : nullptr;
                    offset += record.size;

                    const bool is_removal = record.type == CommandType::Remove;
                    if (is_removal || record.type == CommandType::Add) {
                        // An addition after a removal must not hide the removal from its readers.
                        const bool is_split = !changes.empty() && changes.back().is_removed && !is_removal;
                        if (record.entity != changed || changes.full() || is_split) {
                            flush();
                        }

                        changed = record.entity;
                        changes.push_back({.component = record.component, .is_removed = is_removal, .value = value});
                        continue;
                    }

                    flush();
                    if (record.type == CommandType::Create) {
                        if (!storage.contains(record.group)) {
                            storage.release_entity(record.entity);
                        } else {
                            WG_VERIFY(
                                storage.place(record.entity, record.group.get_index()),
                                "A world ran out of memory for chunks"
                            );
                        }
                    } else if (record.type == CommandType::Destroy) {
                        storage.destroy({&record.entity, 1});
                    } else if (record.type == CommandType::DestroyList) {
                        storage.destroy(get_entities(record));
                    } else if (record.type == CommandType::AddList || record.type == CommandType::RemoveList) {
                        const bool            is_list_removed = record.type == CommandType::RemoveList;
                        const ComponentChange change{record.component, is_list_removed, value};
                        WG_VERIFY(
                            storage.change(get_entities(record), {&change, 1}, version),
                            "A world ran out of memory for chunks"
                        );
                    } else {
                        instantiate(*record.prefab, record.group, record.component, value, record.entity);
                    }
                }
            }

            flush();
        }

        namespace {

            void write_message(
                WorldState&    state,
                RecordStream&  stream,
                MessageWriter& writer,
                Entity         target,
                const void*    message
            ) noexcept {
                if (!writer.page) {
                    writer.page = state.pages.acquire();
                }

                const u32 stride = stream.get_layout().stride;
                stream.write_record(writer.page + usize{writer.count} * stride, target, message);
                if (++writer.count == CHUNK_SIZE / stride) {
                    stream.append(writer.page, writer.count);
                    writer.count = 0;
                }
            }

        } // namespace

        void send_message(const SystemBatch& batch, usize word, Entity target, const void* message) noexcept {
            const TypeIndex type = batch.types[word];
            if (type != INVALID_TYPE) {
                WorldState& state = batch.world->get_state();
                write_message(state, *state.streams[type], batch.writers[word], target, message);
            }
        }

        void
        send_messages(const SystemBatch& batch, usize word, Span<const Entity> targets, const void* message) noexcept {
            const TypeIndex type = batch.types[word];
            if (type == INVALID_TYPE) {
                return;
            }

            WorldState&    state  = batch.world->get_state();
            RecordStream&  stream = *state.streams[type];
            MessageWriter& writer = batch.writers[word];
            for (const Entity target : targets) {
                if (target) {
                    write_message(state, stream, writer, target, message);
                }
            }
        }

        const byte* read_record(const SystemBatch& batch, usize word, RecordCursor& cursor) noexcept {
            const TypeIndex type = batch.types[word];
            return RecordStream::read(cursor, batch.world->get_state().streams[type]->get_layout().stride);
        }

    } // namespace detail

    World::World(const WorldDefinition& definition, const WorldDesc& desc) noexcept {
        WG_VERIFY(desc.max_entities && desc.max_entities <= INT32_MAX, "A world needs a valid number of entities");
        m_state = create_object<detail::WorldState>(
            definition.get_registry().get_allocator(),
            WG_ALLOC_META("ecs world"),
            *this,
            definition,
            desc
        );
    }

    World::~World() {
        WG_VERIFY(!m_state->is_running.load(), "A world was destroyed while its systems run");
        WG_VERIFY(!m_state->open_batches.load(), "A world was destroyed before its entity batches");
        destroy_object(m_state->allocator, m_state);
    }

    Entity World::create(EntityGroup group) noexcept {
        check_exclusive(*m_state);
        WG_VERIFY(m_state->storage.contains(group), "The entity group does not exist");
        const Entity entity = m_state->storage.reserve_entity();
        if (!entity) {
            m_state->report_full();
            return {};
        }

        if (!m_state->storage.place(entity, group.get_index())) {
            WG_LOG_ERROR(LOG_ECS, "The world has no memory for more entities");
            m_state->storage.release_entity(entity);
            return {};
        }

        return entity;
    }

    void World::sync() noexcept {
        WG_VERIFY(!m_state->is_running.load(), "Use WorldRun::sync while a list runs");
        m_state->sync();
    }

    void World::destroy(Entity entity) noexcept {
        destroy({&entity, 1});
    }

    void World::destroy(Span<const Entity> entities) noexcept {
        check_exclusive(*m_state);
        m_state->is_full.store(false, std::memory_order_relaxed);
        m_state->storage.destroy(entities);
    }

    Entity World::instantiate(const EntityPrefab& prefab, EntityGroup group) noexcept {
        check_exclusive(*m_state);
        return m_state->instantiate(prefab, group, INVALID_COMPONENT, nullptr);
    }

    bool World::contains(Entity entity) const noexcept {
        check_exclusive(*m_state);
        return m_state->storage.find(entity) != nullptr;
    }

    u32 World::get_entity_count() const noexcept {
        return m_state->storage.get_entity_count();
    }

    u32 World::get_chunk_count() const noexcept {
        return static_cast<u32>(m_state->storage.get_chunks().size());
    }

    void World::add(Entity entity, ComponentId component, const void* value) noexcept {
        add({&entity, 1}, component, value);
    }

    void World::add(Span<const Entity> entities, ComponentId component, const void* value) noexcept {
        check_exclusive(*m_state);
        const detail::ComponentChange change{.component = component, .value = value};
        WG_VERIFY(
            m_state->storage.change(entities, {&change, 1}, m_state->get_change_version()),
            "A world ran out of memory for chunks"
        );
    }

    void World::remove(Entity entity, ComponentId component) noexcept {
        remove({&entity, 1}, component);
    }

    void World::remove(Span<const Entity> entities, ComponentId component) noexcept {
        check_exclusive(*m_state);
        const detail::ComponentChange change{.component = component, .is_removed = true};
        WG_VERIFY(
            m_state->storage.change(entities, {&change, 1}, m_state->get_change_version()),
            "A world ran out of memory for chunks"
        );
    }

    const void* World::find(Entity entity, ComponentId component) const noexcept {
        check_exclusive(*m_state);
        const detail::EntitySlot* slot   = m_state->storage.find(entity);
        const detail::Column*     column = slot ? slot->chunk->find_column(component) : nullptr;
        return column ? slot->chunk->data() + column->offset + usize{slot->row} * column->size : nullptr;
    }

    void* World::edit(Entity entity, ComponentId component) noexcept {
        check_exclusive(*m_state);
        const detail::EntitySlot* slot   = m_state->storage.find(entity);
        const detail::Column*     column = slot ? slot->chunk->find_column(component) : nullptr;
        if (!column) {
            return nullptr;
        }

        detail::mark_changed(*slot->chunk, *column, {slot->row, 1}, m_state->get_change_version());
        return slot->chunk->data() + column->offset + usize{slot->row} * column->size;
    }

    TypeMask World::get_components(Entity entity) const noexcept {
        check_exclusive(*m_state);
        const detail::EntitySlot* slot = m_state->storage.find(entity);
        return slot ? slot->chunk->layout->mask : TypeMask{};
    }

    EntityGroup World::create_group() noexcept {
        check_exclusive(*m_state);
        return m_state->storage.create_group();
    }

    void World::destroy_group(EntityGroup group) noexcept {
        check_exclusive(*m_state);
        WG_VERIFY(
            !group.is_default() && m_state->storage.contains(group),
            "Only an existing group other than the default one can be destroyed"
        );
        m_state->is_full.store(false, std::memory_order_relaxed);
        m_state->storage.destroy_group(group);
    }

    bool World::contains(EntityGroup group) const noexcept {
        check_exclusive(*m_state);
        return m_state->storage.contains(group);
    }

    EntityGroup World::get_group(Entity entity) const noexcept {
        check_exclusive(*m_state);
        const detail::EntitySlot* slot = m_state->storage.find(entity);
        WG_VERIFY(slot, "The entity does not exist");
        return m_state->storage.get_group(slot->chunk->group);
    }

    void World::set_group(Entity entity, EntityGroup group) noexcept {
        check_exclusive(*m_state);
        WG_VERIFY(m_state->storage.contains(group), "The entity group does not exist");
        if (m_state->storage.find(entity)) {
            m_state->storage.move_to_group(entity, group.get_index());
        }
    }

    Result<EntityBatch> World::begin_batch(const EntityBatchDesc& desc) noexcept {
        check_exclusive(*m_state);
        detail::EntityStorage& storage  = m_state->storage;
        const Registry&        registry = m_state->registry();
        u32                    count    = 0;
        WG_TRY(detail::check_blocks(registry, desc.blocks, count));
        if (!storage.contains(desc.group)) {
            return StatusCode::InvalidArgument;
        }

        EntityBatch batch(*this, desc, m_state->allocator);
        m_state->open_batches.fetch_add(1, std::memory_order_relaxed);
        const Status status = [&]() -> Status {
            if (!count) {
                return StatusCode::Ok;
            }

            WG_TRY(batch.m_blocks.try_reserve(desc.blocks.size(), WG_ALLOC_META("ecs batch blocks")));
            WG_TRY(batch.m_entities.try_reserve(count, WG_ALLOC_META("ecs batch entities")));
            for (u32 i = 0; i < count; ++i) {
                const Entity entity = storage.reserve_entity();
                if (!entity) {
                    return StatusCode::OutOfCapacity;
                }

                batch.m_entities.push_back(entity);
            }

            usize chunk_count = 0;
            for (const EntityBlock& block : desc.blocks) {
                const detail::Archetype& archetype =
                    storage.get_archetype(storage.complete(detail::get_mask(registry, block)));
                batch.m_blocks.push_back({.layout = &archetype.layout});
                chunk_count += (usize{block.entity_count} + archetype.layout.capacity - 1) / archetype.layout.capacity;
            }

            WG_TRY(batch.m_chunks.try_reserve(chunk_count, WG_ALLOC_META("ecs batch chunks")));
            u32 first_entity = 0;
            for (usize i = 0; i < desc.blocks.size(); ++i) {
                EntityBatch::Block& block = batch.m_blocks[i];
                block.first_entity        = first_entity;
                block.first_chunk         = static_cast<u32>(batch.m_chunks.size());
                for (u32 left = desc.blocks[i].entity_count; left;) {
                    detail::Chunk* chunk = storage.create_chunk(*block.layout);
                    if (!chunk) {
                        return StatusCode::OutOfMemory;
                    }

                    chunk->count = (std::min)(left, block.layout->capacity);
                    left -= chunk->count;
                    batch.m_chunks.push_back(chunk);
                }

                first_entity += desc.blocks[i].entity_count;
            }

            return StatusCode::Ok;
        }();
        if (!status) {
            cancel(batch);
            return status;
        }

        return batch;
    }

    bool World::commit(EntityBatch& batch, u32 max_entities) noexcept {
        check_exclusive(*m_state);
        WG_VERIFY(batch.m_world == this, "The entity batch belongs to another world or is closed");
        WG_VERIFY(
            batch.m_filled_count.load(std::memory_order_acquire) == batch.m_blocks.size(),
            "Fill every block of an entity batch exactly once before its commit"
        );
        WG_VERIFY(m_state->storage.contains(batch.m_desc.group), "The group of the entity batch does not exist");
        const u32 version = m_state->get_change_version();
        const u32 first   = batch.m_committed_entities;
        while (batch.m_committed_chunks < batch.m_chunks.size()) {
            if (batch.m_committed_entities - first >= max_entities) {
                return false;
            }

            detail::Chunk& chunk = *batch.m_chunks[batch.m_committed_chunks++];
            batch.m_committed_entities += chunk.count;
            m_state->storage.attach_chunk(chunk, batch.m_desc.group.get_index(), version);
        }

        close(batch);
        return true;
    }

    void World::cancel(EntityBatch& batch) noexcept {
        check_exclusive(*m_state);
        WG_VERIFY(batch.m_world == this, "The entity batch belongs to another world or is closed");
        for (detail::Chunk* chunk : batch.m_chunks.as_span().subspan(batch.m_committed_chunks)) {
            m_state->storage.release_chunk(chunk);
        }

        for (const Entity entity : batch.m_entities.as_span().subspan(batch.m_committed_entities)) {
            m_state->storage.release_entity(entity);
        }

        batch.m_entities.release();
        close(batch);
    }

    void World::close(EntityBatch& batch) noexcept {
        batch.m_chunks.release();
        batch.m_world = nullptr;
        m_state->open_batches.fetch_sub(1, std::memory_order_relaxed);
    }

    const WorldDefinition& World::get_definition() const noexcept {
        return m_state->definition;
    }

    ComponentId World::get_component(const TypeKey& key) const noexcept {
        return m_state->registry().get_component(key);
    }

    void* World::find_data(const TypeKey& key) const noexcept {
        check_exclusive(*m_state);
        return m_state->data[m_state->registry().get_world_data(key)];
    }

    void World::send_message(Entity target, const TypeKey& key, const void* message) noexcept {
        check_exclusive(*m_state);
        const TypeIndex stream = m_state->definition.get_message_stream(m_state->registry().get_message(key));
        if (stream != INVALID_TYPE) {
            m_state->streams[stream]->append(target, message);
        }
    }

    void World::send_messages(Span<const Entity> targets, const TypeKey& key, const void* message) noexcept {
        check_exclusive(*m_state);
        const TypeIndex stream = m_state->definition.get_message_stream(m_state->registry().get_message(key));
        if (stream != INVALID_TYPE) {
            m_state->streams[stream]->append(targets, message);
        }
    }

} // namespace wmoge::ecs
