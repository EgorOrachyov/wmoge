// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "entity_storage_internal.hpp"
#include "page_source_internal.hpp"
#include "record_stream_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/commands.hpp>
#include <wmoge/ecs/storage.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/ecs/world_definition.hpp>

#include <atomic>
#include <mutex>

namespace wmoge::ecs::detail {

    enum class CommandType : u8 {
        Create,
        Destroy,
        Add,
        Remove,
        Instantiate,
        DestroyList,
        AddList,
        RemoveList,
    };

    /**
     * @brief Followed by the component value and, for lists, by the entities, which fill the rest of the record.
     * Both start at multiples of 8 bytes, and values are only copied.
     */
    struct CommandRecord {
        CommandType         type      = CommandType::Create;
        bool                has_value = false;
        ComponentId         component = INVALID_COMPONENT;
        u32                 size      = 0; ///< Bytes of the record with its value.
        Entity              entity;        ///< Null for lists.
        EntityGroup         group;
        const EntityPrefab* prefab = nullptr;
    };

    struct CommandPage {
        CommandPage* next = nullptr;
        u32          size = 0; ///< Used bytes after this header.

        static constexpr u32 CAPACITY = CHUNK_SIZE - 16;

        [[nodiscard]] byte* data() noexcept { return reinterpret_cast<byte*>(this + 1); }
    };

    static_assert(sizeof(CommandPage) == 16 && sizeof(CommandRecord) % 8 == 0);

    /** @brief Return the bytes that a value takes in a record. */
    [[nodiscard]] constexpr u32 get_value_space(u32 value_size) noexcept {
        return (value_size + 7) & ~u32{7};
    }

    /** @brief Commands of a completed system. */
    struct PendingCommands {
        u64         order = 0; ///< Run of the list, followed by the position of the system.
        CommandList list;
    };

    /** @brief Whether an access word reads records of a stream. */
    [[nodiscard]] constexpr bool is_reader(AccessKind kind) noexcept {
        return kind == AccessKind::Receive || kind == AccessKind::Removed;
    }

    struct BatchRange {
        u32 first_range = 0;
        u32 range_count = 0;
    };

    /** @brief State of one system in one world. The arrays keep their capacity between runs. */
    struct NodeState {
        explicit NodeState(Allocator& allocator) noexcept
            : archetypes(allocator),
              ranges(allocator),
              parts(allocator),
              batches(allocator),
              commands(allocator),
              messages(allocator),
              message_counts(allocator),
              cursors(allocator) {}

        u32                 version         = 0;
        u32                 last_run        = 0;
        u32                 seen_archetypes = 0; ///< Archetypes that were compared with the query.
        Array<u32>          archetypes;          ///< Matching ones.
        Array<ChunkRange>   ranges;
        Array<ChunkRange>   parts; ///< Filled while ranges are split.
        Array<BatchRange>   batches;
        Array<CommandList>  commands; ///< One per batch.
        Array<MessageRef>   messages; ///< Unread messages, grouped by chunk.
        Array<u32>          message_counts;
        Array<RecordCursor> cursors; ///< One per access word.
        std::atomic<u32>    remaining_batches{0};
    };

    struct WorldState {
        WorldState(World& owner, const WorldDefinition& world_definition, const WorldDesc& desc) noexcept;
        ~WorldState();

        [[nodiscard]] const Registry& registry() const noexcept { return definition.get_registry(); }

        /** @brief Version of changes outside of systems. Newer than all systems that have started. */
        [[nodiscard]] u32 get_change_version() const noexcept {
            return last_version.load(std::memory_order_relaxed) + 1;
        }

        void release_commands(CommandList& list) noexcept;

        /** @brief Report a full world once until the next `sync`. */
        void report_full() noexcept;

        /**
         * @brief Create all entities of a prefab. A value replaces that component of the first entity.
         * @param root Reserved identity of the first entity, or null to choose one. Released if nothing is created.
         */
        Entity instantiate(
            const EntityPrefab& prefab,
            EntityGroup         group,
            ComponentId         component,
            const void*         value,
            Entity              root = {}
        ) noexcept;

        /** @brief Apply all pending commands in order. */
        void sync() noexcept;

        World&                 world;
        const WorldDefinition& definition;
        Allocator&             allocator;
        PageSource             pages;
        EntityStorage          storage;
        Array<void*>           data;    ///< One object per registered world data type.
        Array<RecordStream*>   streams; ///< One per stream of the definition.
        Array<NodeState*>      nodes;
        Array<PendingCommands> pending_commands;
        std::mutex             pending_mutex;
        Array<Entity>          new_entities; ///< Identities while a prefab is copied.
        std::atomic<u32>       last_version{0};
        std::atomic<u32>       active_systems{0};
        std::atomic<u32>       open_batches{0};
        std::atomic<bool>      is_running{false};
        std::atomic<bool>      is_full{false};
        u64                    run_count = 0;

    private:
        void apply(CommandList& list) noexcept;
        [[nodiscard]] Span<const Entity> get_entities(const CommandRecord& record) const noexcept;
    };

    /** @brief Component arrays of a block, checked against the registry. */
    [[nodiscard]] Status
    check_blocks(const Registry& registry, Span<const EntityBlock> blocks, u32& out_entity_count) noexcept;

    /** @brief Components of a block without companions. */
    [[nodiscard]] TypeMask get_mask(const Registry& registry, const EntityBlock& block) noexcept;

    /**
     * @brief Copy a range of entities of a block into consecutive rows and resolve their references.
     * Components that the block does not list get their defaults.
     */
    [[nodiscard]] Status copy_block(
        const Registry&    registry,
        const EntityBlock& block,
        u32                first,
        u32                count,
        Chunk&             chunk,
        u32                row,
        Span<const Entity> entities,
        Span<const u64>    asset_handles
    ) noexcept;

} // namespace wmoge::ecs::detail
