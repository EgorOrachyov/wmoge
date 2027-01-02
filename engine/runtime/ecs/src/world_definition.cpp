// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/world_definition.hpp>

#include "growth_internal.hpp"
#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <algorithm>

namespace wmoge::ecs {

    namespace {

        // Enough for one chunk of small entities, or for a handful of expensive ones.
        constexpr u32 DEFAULT_CHUNK_GRAIN  = 1024;
        constexpr u32 DEFAULT_ENTITY_GRAIN = 16;

        using detail::Access;
        using detail::AccessKind;
        using detail::NodeRecord;
        using detail::StreamRecord;
        using detail::SystemRecord;

        [[nodiscard]] bool is_conflict(const NodeRecord& a, const NodeRecord& b) noexcept {
            const auto touches = [](const NodeRecord& writer, const NodeRecord& other) {
                return writer.written_components.intersects(other.read_components)
                       || writer.written_components.intersects(other.written_components)
                       || writer.written_data.intersects(other.read_data)
                       || writer.written_data.intersects(other.written_data) || writer.sent.intersects(other.received);
            };
            return !a.system || !b.system || touches(a, b) || touches(b, a);
        }

    } // namespace

    namespace detail {

        class DefinitionBuilder {
        public:
            DefinitionBuilder(Registry& registry, const WorldDefinitionDesc& desc) noexcept
                : m_registry(registry),
                  m_desc(desc),
                  m_definition(registry) {}

            [[nodiscard]] Result<WorldDefinition> build() noexcept {
                m_registry.freeze();
                if (m_registry.m_has_errors) {
                    WG_LOG_ERROR(LOG_ECS, "World '{}': the registry has errors", m_desc.name);
                    m_is_valid = false;
                }

                add_list(m_desc.logic, ListKind::Logic);
                add_list(m_desc.tick, ListKind::Tick);
                add_list(m_desc.frame, ListKind::Frame);
                if (!m_is_valid) {
                    return StatusCode::InvalidArgument;
                }

                add_streams();
                add_dependencies(ListKind::Logic);
                add_dependencies(ListKind::Tick);
                add_dependencies(ListKind::Frame);
                return std::move(m_definition);
            }

        private:
            void add_list(Span<const SystemEntry> entries, ListKind list) noexcept {
                Array<NodeRecord>& nodes = m_definition.m_nodes;
                make_room(nodes, entries.size() + 1, WG_ALLOC_META("ecs definition systems"));
                for (const SystemEntry& entry : entries) {
                    add_entry(entry);
                }

                m_definition.m_first_node[static_cast<u32>(list) + 1] = static_cast<u32>(nodes.size());
            }

            void add_entry(const SystemEntry& entry) noexcept {
                NodeRecord node{.id = StringId::from_string(entry.name)};
                if (entry.name == SYNC_NAME) {
                    if (entry.parallel || entry.grain) {
                        report(entry, "cannot have a parallel level or grain");
                    }

                    m_definition.m_nodes.push_back(node);
                    return;
                }

                const u32* index = m_registry.m_system_ids.find(node.id);
                if (!index) {
                    report(entry, "is not registered");
                    return;
                }

                for (const NodeRecord& other : m_definition.m_nodes) {
                    if (other.system && other.id == node.id) {
                        report(entry, "is listed twice");
                        return;
                    }
                }

                node.system   = &m_registry.m_systems[*index];
                node.parallel = entry.parallel.value_or(node.system->options.parallel);
                node.grain    = entry.grain.value_or(node.system->options.grain);
                if (node.parallel > Parallel::Entities || (entry.grain && !*entry.grain)) {
                    report(entry, "needs a valid parallel level and a positive grain");
                }

                if (!node.grain) {
                    node.grain = node.parallel == Parallel::Entities ? DEFAULT_ENTITY_GRAIN : DEFAULT_CHUNK_GRAIN;
                }

                resolve(entry, node);
                check(entry, node);
                m_definition.m_nodes.push_back(node);
            }

            /** @brief Find the number of every accessed type. */
            void resolve(const SystemEntry& entry, NodeRecord& node) noexcept {
                node.first_type = static_cast<u32>(m_definition.m_types.size());
                for (usize i = 0; i < node.system->accesses.size(); ++i) {
                    const Access&    access = node.system->accesses[i];
                    const TypeIndex* found  = get_table(access.kind).find(access.type.id);
                    push(m_definition.m_types, found ? *found : INVALID_TYPE, WG_ALLOC_META("ecs definition types"));
                    if (!found) {
                        report_type(entry, "uses", access.type.name, "which is not registered");
                        continue;
                    }

                    const TypeIndex type = *found;
                    switch (access.kind) {
                        case AccessKind::Read:
                        case AccessKind::Changed:
                            node.required.set(type);
                            node.read_components.set(type);
                            break;
                        case AccessKind::Write:
                            node.required.set(type);
                            node.written_components.set(type);
                            break;
                        case AccessKind::OptionalRead:
                        case AccessKind::ReadAny:
                            node.read_components.set(type);
                            break;
                        case AccessKind::OptionalWrite:
                        case AccessKind::WriteAny:
                            node.written_components.set(type);
                            break;
                        case AccessKind::With:
                            node.required.set(type);
                            break;
                        case AccessKind::Without:
                            node.excluded.set(type);
                            break;
                        case AccessKind::ReadWorld:
                            node.read_data.set(type);
                            break;
                        case AccessKind::WriteWorld:
                            node.written_data.set(type);
                            break;
                        case AccessKind::Send:
                            node.sent.set(type);
                            break;
                        case AccessKind::Receive:
                            node.received.set(type);
                            node.receive_word = static_cast<u32>(i);
                            node.has_receive  = true;
                            break;
                        case AccessKind::Removed:
                            if (!m_registry.get_component_info(type).track_removal) {
                                report_type(entry, "reads removed", access.type.name, "which lacks track_removal");
                            }

                            break;
                    }

                    node.has_components = node.has_components || is_component_word(access.kind);
                }
            }

            /** @brief Reject accesses that batches running at the same time could not share. */
            void check(const SystemEntry& entry, NodeRecord& node) noexcept {
                if (node.required.intersects(node.excluded)) {
                    report(entry, "requires and excludes the same component");
                }

                if (!node.has_components && !node.has_receive) {
                    // Nothing can be split, so the system runs once.
                    node.parallel = Parallel::Single;
                }

                if (node.parallel == Parallel::Single) {
                    return;
                }

                if (!node.has_components) {
                    report(entry, "receives messages without component words and needs the level Single");
                }

                for (const Access& access : node.system->accesses) {
                    if (access.kind == AccessKind::WriteAny || access.kind == AccessKind::WriteWorld) {
                        report_type(entry, "writes", access.type.name, "of the whole world and needs the level Single");
                    } else if (access.kind == AccessKind::Removed) {
                        report_type(entry, "reads removed", access.type.name, "and needs the level Single");
                    } else if (access.kind == AccessKind::ReadAny) {
                        const ComponentId component = m_registry.find_component(access.type.id);
                        if (component != INVALID_COMPONENT && node.written_components.contains(component)) {
                            report_type(
                                entry,
                                "writes and reads",
                                access.type.name,
                                "of any entity and needs the level Single"
                            );
                        }
                    }
                }
            }

            /** @brief Create a stream for each message and removed component that a listed system reads. */
            void add_streams() noexcept {
                const usize message_count   = m_registry.m_messages.size();
                const usize component_count = m_registry.m_components.size();
                fill(m_definition.m_message_streams, message_count);
                fill(m_definition.m_removal_streams, component_count);
                for (usize i = 0; i < message_count; ++i) {
                    const MessageRecord& message = m_registry.m_messages[i];
                    m_definition.m_message_streams[i] =
                        add_stream(AccessKind::Receive, static_cast<TypeIndex>(i), message.size, message.alignment);
                }

                for (usize i = 0; i < component_count; ++i) {
                    const ComponentInfo& component = m_registry.m_components[i].info;
                    m_definition.m_removal_streams[i] =
                        add_stream(AccessKind::Removed, static_cast<TypeIndex>(i), component.size, component.alignment);
                }

                for (const NodeRecord& node : m_definition.m_nodes) {
                    for (usize i = 0; node.system && i < node.system->accesses.size(); ++i) {
                        const AccessKind kind = node.system->accesses[i].kind;
                        TypeIndex&       type = m_definition.m_types[node.first_type + i];
                        if (kind == AccessKind::Send || kind == AccessKind::Receive) {
                            type = m_definition.m_message_streams[type];
                        } else if (kind == AccessKind::Removed) {
                            type = m_definition.m_removal_streams[type];
                        }
                    }
                }
            }

            [[nodiscard]] bool has_reader(AccessKind kind, TypeIndex type) const noexcept {
                for (const NodeRecord& node : m_definition.m_nodes) {
                    for (usize i = 0; node.system && i < node.system->accesses.size(); ++i) {
                        if (node.system->accesses[i].kind == kind
                            && m_definition.m_types[node.first_type + i] == type) {
                            return true;
                        }
                    }
                }

                return false;
            }

            [[nodiscard]] TypeIndex add_stream(AccessKind kind, TypeIndex type, u32 size, u32 alignment) noexcept {
                if (!has_reader(kind, type)) {
                    return INVALID_TYPE;
                }

                const u32          record_alignment = (std::max)(alignment, static_cast<u32>(alignof(Entity)));
                const u32          offset           = static_cast<u32>(get_record_offset(alignment));
                const StreamRecord stream{
                    .value_size   = size,
                    .value_offset = offset,
                    .stride       = (offset + size + record_alignment - 1) & ~(record_alignment - 1),
                };
                const auto index = static_cast<TypeIndex>(m_definition.m_streams.size());
                push(m_definition.m_streams, stream, WG_ALLOC_META("ecs definition streams"));
                return index;
            }

            /** @brief Let every entry wait for the conflicting ones before it, except those it reaches indirectly. */
            void add_dependencies(ListKind list) noexcept {
                const u32 size  = m_definition.size(list);
                const u32 first = m_definition.get_first_node(list);
                const u32 words = (size + 63) / 64;
                if (!size) {
                    return;
                }

                // One row per entry with a bit for each entry that completes before it.
                Array<u64> completed(m_registry.get_allocator());
                completed.reserve(usize{size} * words, WG_ALLOC_META("ecs definition order"));
                completed.resize(usize{size} * words);
                for (u32 i = 0; i < size; ++i) {
                    NodeRecord& node      = m_definition.m_nodes[first + i];
                    u64*        row       = completed.data() + usize{i} * words;
                    node.first_dependency = static_cast<u32>(m_definition.m_dependencies.size());
                    for (u32 other = i; other-- > 0;) {
                        const bool is_reached = (row[other / 64] >> (other % 64)) & 1;
                        if (is_reached || !is_conflict(m_definition.m_nodes[first + other], node)) {
                            continue;
                        }

                        push(m_definition.m_dependencies, other, WG_ALLOC_META("ecs definition dependencies"));
                        ++node.dependency_count;
                        row[other / 64] |= u64{1} << (other % 64);
                        for (u32 word = 0; word < words; ++word) {
                            row[word] |= completed[usize{other} * words + word];
                        }
                    }
                }
            }

            static void fill(Array<TypeIndex>& types, usize count) noexcept {
                if (count) {
                    types.reserve(count, WG_ALLOC_META("ecs definition streams"));
                    types.resize(count);
                    std::fill(types.begin(), types.end(), INVALID_TYPE);
                }
            }

            [[nodiscard]] const HashMap<StringId, TypeIndex>& get_table(AccessKind kind) const noexcept {
                switch (kind) {
                    case AccessKind::ReadWorld:
                    case AccessKind::WriteWorld:
                        return m_registry.m_world_data_ids;
                    case AccessKind::Send:
                    case AccessKind::Receive:
                        return m_registry.m_message_ids;
                    default:
                        return m_registry.m_component_ids;
                }
            }

            void report(const SystemEntry& entry, StringView problem) noexcept {
                WG_LOG_ERROR(LOG_ECS, "World '{}': '{}' {}", m_desc.name, entry.name, problem);
                m_is_valid = false;
            }

            void report_type(const SystemEntry& entry, StringView verb, StringView type, StringView problem) noexcept {
                WG_LOG_ERROR(LOG_ECS, "World '{}': '{}' {} '{}' {}", m_desc.name, entry.name, verb, type, problem);
                m_is_valid = false;
            }

        private:
            Registry&                  m_registry;
            const WorldDefinitionDesc& m_desc;
            WorldDefinition            m_definition;
            bool                       m_is_valid = true;
        };

    } // namespace detail

    SystemNode WorldDefinition::get_node(ListKind list, u32 index) const noexcept {
        WG_VERIFY(index < size(list));
        const NodeRecord& node = m_nodes[get_first_node(list) + index];
        return {
            .name          = node.id,
            .is_sync       = !node.system,
            .parallel      = node.parallel,
            .grain         = node.grain,
            .has_messages  = node.has_receive,
            .runs_inactive = node.system && node.system->options.runs_inactive,
            .dependencies  = m_dependencies.as_span().subspan(node.first_dependency, node.dependency_count),
        };
    }

    bool WorldDefinition::has_conflict(ListKind list, u32 first, u32 second) const noexcept {
        WG_VERIFY(first < size(list) && second < size(list));
        return is_conflict(m_nodes[get_first_node(list) + first], m_nodes[get_first_node(list) + second]);
    }

    Result<WorldDefinition> create_definition(Registry& registry, const WorldDefinitionDesc& desc) noexcept {
        return detail::DefinitionBuilder(registry, desc).build();
    }

} // namespace wmoge::ecs
