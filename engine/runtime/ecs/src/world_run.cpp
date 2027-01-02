// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/world_run.hpp>

#include "growth_internal.hpp"
#include "world_state_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>

#include <algorithm>
#include <utility>

namespace wmoge::ecs {

    namespace detail {

        namespace {

            /** @brief Finds the share of every batch before a system runs. */
            class Preparation {
            public:
                Preparation(WorldState& state, const NodeRecord& node, NodeState& node_state) noexcept
                    : m_state(state),
                      m_node(node),
                      m_node_state(node_state),
                      m_types(state.definition.get_types(node)) {}

                void run() noexcept {
                    m_node_state.ranges.clear();
                    m_node_state.batches.clear();
                    open_cursors();
                    if (m_node.has_components) {
                        find_archetypes();
                    }

                    if (m_node.has_receive) {
                        group_messages();
                    } else if (m_node.has_components) {
                        find_chunks();
                    }

                    find_batches();
                }

            private:
                void open_cursors() noexcept {
                    for (usize i = 0; i < m_types.size(); ++i) {
                        const AccessKind kind = m_node.system->accesses[i].kind;
                        if (is_reader(kind)) {
                            m_state.streams[m_types[i]]->open(m_node_state.cursors[i]);
                        }
                    }
                }

                void find_archetypes() noexcept {
                    const Span<Archetype* const> archetypes = m_state.storage.get_archetypes();
                    for (u32& i = m_node_state.seen_archetypes; i < archetypes.size(); ++i) {
                        const TypeMask& mask = archetypes[i]->layout.mask;
                        if (mask.contains_all(m_node.required) && !mask.intersects(m_node.excluded)) {
                            push(m_node_state.archetypes, i, WG_ALLOC_META("ecs system archetypes"));
                        }
                    }
                }

                [[nodiscard]] bool matches(Chunk& chunk) const noexcept {
                    const TypeMask& mask = chunk.layout->mask;
                    return mask.contains_all(m_node.required) && !mask.intersects(m_node.excluded) && is_changed(chunk);
                }

                [[nodiscard]] bool is_changed(Chunk& chunk) const noexcept {
                    for (usize i = 0; i < m_types.size(); ++i) {
                        if (m_node.system->accesses[i].kind == AccessKind::Changed) {
                            const Column& column  = *chunk.find_column(m_types[i]);
                            const u32     version = chunk.version(column).load(std::memory_order_relaxed);
                            if (!is_newer(version, m_node_state.last_run)) {
                                return false;
                            }
                        }
                    }

                    return true;
                }

                void find_chunks() noexcept {
                    const Span<Archetype* const> archetypes = m_state.storage.get_archetypes();
                    for (const u32 index : m_node_state.archetypes) {
                        const Array<ChunkEntry>& chunks = archetypes[index]->chunks;
                        make_room(m_node_state.ranges, chunks.size(), WG_ALLOC_META("ecs system chunks"));
                        for (const ChunkEntry& entry : chunks) {
                            if (is_changed(*entry.chunk)) {
                                m_node_state.ranges.push_back({.chunk = entry.chunk, .end = entry.count});
                            }
                        }
                    }
                }

                /** @brief Collect the unread messages with an existing target and sort them by chunk. */
                void group_messages() noexcept {
                    const TypeIndex type   = m_types[m_node.receive_word];
                    const u32       stride = m_state.streams[type]->get_layout().stride;
                    RecordCursor    cursor = m_node_state.cursors[m_node.receive_word];
                    const auto      count  = static_cast<usize>(cursor.end - cursor.position);
                    m_node_state.messages.clear();
                    if (!count) {
                        return;
                    }

                    make_room(m_node_state.messages, count, WG_ALLOC_META("ecs system messages"));
                    if (!m_node.has_components) {
                        while (const byte* record = RecordStream::read(cursor, stride)) {
                            const Entity target = get_target(record);
                            if (!target || m_state.storage.find(target)) {
                                m_node_state.messages.push_back({.record = record});
                            }
                        }

                        push(
                            m_node_state.ranges,
                            ChunkRange{
                                .messages      = m_node_state.messages.data(),
                                .message_count = static_cast<u32>(m_node_state.messages.size()),
                            },
                            WG_ALLOC_META("ecs system chunks")
                        );
                        return;
                    }

                    // Counting sort by the position of the chunk in the world.
                    const Span<Chunk* const> chunks = m_state.storage.get_chunks();
                    Array<u32>&              counts = m_node_state.message_counts;
                    counts.clear();
                    make_room(counts, chunks.size(), WG_ALLOC_META("ecs system message counts"));
                    counts.resize(chunks.size());
                    for (RecordCursor pass = cursor; const byte* record = RecordStream::read(pass, stride);) {
                        if (const EntitySlot* slot = m_state.storage.find(get_target(record))) {
                            ++counts[slot->chunk->index];
                        }
                    }

                    u32 first = 0;
                    for (usize i = 0; i < counts.size(); ++i) {
                        const u32 size = counts[i];
                        if (size && matches(*chunks[i])) {
                            push(
                                m_node_state.ranges,
                                ChunkRange{
                                    .chunk         = chunks[i],
                                    .end           = chunks[i]->count,
                                    .messages      = m_node_state.messages.data() + first,
                                    .message_count = size,
                                },
                                WG_ALLOC_META("ecs system chunks")
                            );
                            counts[i] = first;
                            first += size;
                        } else {
                            counts[i] = SKIPPED;
                        }
                    }

                    m_node_state.messages.resize(first);
                    while (const byte* record = RecordStream::read(cursor, stride)) {
                        const EntitySlot* slot = m_state.storage.find(get_target(record));
                        if (slot && counts[slot->chunk->index] != SKIPPED) {
                            m_node_state.messages[counts[slot->chunk->index]++] = {record, slot->row};
                        }
                    }
                }

                void find_batches() noexcept {
                    const Array<ChunkRange>& ranges = m_node_state.ranges;
                    if (m_node.parallel == Parallel::Single) {
                        add_batch(0, static_cast<u32>(ranges.size()));
                        return;
                    }

                    if (m_node.parallel == Parallel::Entities) {
                        split_ranges();
                        for (u32 i = 0; i < ranges.size(); ++i) {
                            add_batch(i, 1);
                        }

                        return;
                    }

                    const bool by_archetype = m_node.parallel == Parallel::Archetypes;
                    if (by_archetype && m_node.has_receive) {
                        std::sort(
                            m_node_state.ranges.begin(),
                            m_node_state.ranges.end(),
                            [](const ChunkRange& left, const ChunkRange& right) {
                                return left.chunk->layout->index < right.chunk->layout->index;
                            }
                        );
                    }

                    u32 first = 0;
                    u32 size  = 0;
                    for (u32 i = 0; i < ranges.size(); ++i) {
                        size += get_size(ranges[i]);
                        const bool is_last = i + 1 == ranges.size();
                        const bool is_full = by_archetype
                                                 ? !is_last && ranges[i].chunk->layout != ranges[i + 1].chunk->layout
                                                 : size >= m_node.grain;
                        if (is_last || is_full) {
                            add_batch(first, i + 1 - first);
                            first = i + 1;
                            size  = 0;
                        }
                    }
                }

                /** @brief Cut chunks into parts of `grain` entities in the same order. Messages of an entity stay together. */
                void split_ranges() noexcept {
                    Array<ChunkRange>& parts = m_node_state.parts;
                    parts.clear();
                    MessageRef* messages = m_node_state.messages.data();
                    for (ChunkRange rest : m_node_state.ranges) {
                        if (m_node.has_receive) {
                            // The ranges list the messages in the order of the array.
                            std::sort(
                                messages,
                                messages + rest.message_count,
                                [](const MessageRef& left, const MessageRef& right) { return left.row < right.row; }
                            );
                            messages += rest.message_count;
                        }

                        while (get_size(rest)) {
                            ChunkRange part = rest;
                            if (m_node.has_receive) {
                                u32 size = (std::min)(m_node.grain, rest.message_count);
                                while (size < rest.message_count
                                       && rest.messages[size].row == rest.messages[size - 1].row) {
                                    ++size;
                                }

                                part.message_count = size;
                                rest.messages += size;
                                rest.message_count -= size;
                            } else {
                                part.end   = rest.begin + (std::min)(m_node.grain, rest.end - rest.begin);
                                rest.begin = part.end;
                            }

                            push(parts, part, WG_ALLOC_META("ecs system chunks"));
                        }
                    }

                    std::swap(m_node_state.ranges, parts);
                }

                [[nodiscard]] u32 get_size(const ChunkRange& range) const noexcept {
                    return m_node.has_receive ? range.message_count : range.end - range.begin;
                }

                void add_batch(u32 first, u32 count) noexcept {
                    push(m_node_state.batches, BatchRange{first, count}, WG_ALLOC_META("ecs system batches"));
                }

                [[nodiscard]] static Entity get_target(const byte* record) noexcept {
                    return *reinterpret_cast<const Entity*>(record);
                }

            private:
                static constexpr u32 SKIPPED = 0xffffffff;

                WorldState&           m_state;
                const NodeRecord&     m_node;
                NodeState&            m_node_state;
                Span<const TypeIndex> m_types;
            };

            /** @brief Hand over the results of all batches and let the readers pass their records. */
            void complete(WorldState& state, const NodeRecord& node, NodeState& node_state, u64 order) noexcept {
                CommandList commands;
                for (CommandList& list : node_state.commands) {
                    if (list.first) {
                        (commands.last ? commands.last->next : commands.first) = list.first;
                        commands.last                                          = list.last;
                        list                                                   = {};
                    }
                }

                if (commands.first) {
                    const std::lock_guard lock(state.pending_mutex);
                    push(state.pending_commands, PendingCommands{order, commands}, WG_ALLOC_META("ecs commands"));
                }

                const Span<const TypeIndex> types = state.definition.get_types(node);
                for (usize i = 0; i < types.size(); ++i) {
                    if (is_reader(node.system->accesses[i].kind)) {
                        state.streams[types[i]]->close(node_state.cursors[i]);
                    }
                }

                node_state.last_run = node_state.version;
                state.active_systems.fetch_sub(1, std::memory_order_release);
            }

        } // namespace

    } // namespace detail

    WorldRun::WorldRun(World& world, ListKind list, const Step& step) noexcept
        : m_world(world),
          m_list(list),
          m_step(step) {
        detail::WorldState& state = world.get_state();
        WG_VERIFY(!state.is_running.exchange(true), "The world is already running a list");
        m_order = state.run_count++ << 32;
    }

    WorldRun::~WorldRun() {
        detail::WorldState& state = m_world.get_state();
        WG_VERIFY(state.active_systems.load(std::memory_order_acquire) == 0, "A system has not run all its batches");
        state.is_running.store(false);
    }

    u32 WorldRun::prepare(u32 node) noexcept {
        WG_PROFILE_SCOPE("ecs prepare system");
        detail::WorldState& state = m_world.get_state();
        WG_VERIFY(node < state.definition.size(m_list));
        const u32                 index      = state.definition.get_first_node(m_list) + node;
        const detail::NodeRecord& record     = state.definition.get_nodes()[index];
        detail::NodeState&        node_state = *state.nodes[index];
        WG_VERIFY(record.system, "Call sync for a synchronization point");
        if (!m_step.is_active && !record.system->options.runs_inactive) {
            return 0; // It continues from its last run later.
        }

        WG_ASSERT(node_state.remaining_batches.load() == 0, "A system was prepared before its last run completed");

        state.active_systems.fetch_add(1, std::memory_order_relaxed);
        node_state.version = state.last_version.fetch_add(1, std::memory_order_relaxed) + 1;
        detail::Preparation(state, record, node_state).run();

        const auto count = static_cast<u32>(node_state.batches.size());
        detail::make_room(node_state.commands, count, WG_ALLOC_META("ecs system commands"));
        node_state.commands.clear();
        node_state.commands.resize(count);
        node_state.remaining_batches.store(count, std::memory_order_relaxed);
        if (!count) {
            detail::complete(state, record, node_state, m_order + node);
        }

        return count;
    }

    void WorldRun::execute(u32 node, u32 batch, ScratchAllocator& scratch, u32 worker_index) noexcept {
        detail::WorldState&       state      = m_world.get_state();
        const u32                 index      = state.definition.get_first_node(m_list) + node;
        const detail::NodeRecord& record     = state.definition.get_nodes()[index];
        detail::NodeState&        node_state = *state.nodes[index];
        const detail::BatchRange& range      = node_state.batches[batch];

        detail::MessageWriter     writers[detail::MAX_WORDS];
        const detail::SystemBatch system_batch{
            .world      = &m_world,
            .types      = state.definition.get_types(record).data(),
            .ranges     = node_state.ranges.as_span().subspan(range.first_range, range.range_count),
            .slots      = state.storage.get_slots(),
            .world_data = state.data.data(),
            .cursors    = node_state.cursors.data(),
            .writers    = writers,
            .version    = node_state.version,
            .last_run   = node_state.last_run,
        };
        Context context(m_step, m_world, node_state.commands[batch], scratch, worker_index);
        record.system->invoke(record.system->function, context, system_batch);

        const Span<const TypeIndex> types = state.definition.get_types(record);
        for (usize i = 0; i < types.size(); ++i) {
            if (writers[i].page) {
                state.streams[types[i]]->append(writers[i].page, writers[i].count);
                state.pages.release(writers[i].page);
            }
        }

        if (node_state.remaining_batches.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            detail::complete(state, record, node_state, m_order + node);
        }
    }

    void WorldRun::sync() noexcept {
        detail::WorldState& state = m_world.get_state();
        WG_VERIFY(state.active_systems.load(std::memory_order_acquire) == 0, "Synchronization needs exclusive access");
        state.sync();
    }

    void run(World& world, ListKind list, const Step& step) noexcept {
        const WorldDefinition& definition = world.get_definition();
        detail::PageSource&    pages      = world.get_state().pages;
        ScratchAllocator       scratch(pages.get_allocator());
        WorldRun               world_run(world, list, step);
        for (u32 node = 0; node < definition.size(list); ++node) {
            if (definition.get_node(list, node).is_sync) {
                world_run.sync();
                continue;
            }

            const u32 count = world_run.prepare(node);
            for (u32 batch = 0; batch < count; ++batch) {
                pages.provision_scratch();
                world_run.execute(node, batch, scratch);
                scratch.reset();
            }
        }
    }

} // namespace wmoge::ecs
