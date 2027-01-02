// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/ecs/type_mask.hpp>

#include <atomic>

// Memory layout behind queries. Systems use Query instead.
namespace wmoge::ecs::detail {

    inline constexpr u32 CHUNK_SIZE = 16 * 1024;
    inline constexpr u8  NO_COLUMN  = 0xff;

    /** @brief Array of one component in every chunk of an archetype. */
    struct Column {
        ComponentId component      = INVALID_COMPONENT;
        u32         size           = 0; ///< Bytes per entity, zero for a tag.
        u32         offset         = 0; ///< Bytes from the start of the chunk.
        u32         version_offset = 0; ///< Array with a version per entity, zero if untracked.
    };

    struct Chunk;

    /** @brief The count sits next to the pointer, so that listing chunks does not touch their memory. */
    struct ChunkEntry {
        Chunk* chunk = nullptr;
        u32    count = 0;
    };

    /** @brief Set of components with the layout of its chunks. */
    struct ArchetypeLayout {
        TypeMask      mask;
        const Column* columns       = nullptr;
        u32           column_count  = 0;
        u32           capacity      = 0; ///< Entities per chunk.
        u32           entity_offset = 0;
        u32           index         = 0;
        u8            column_of[MAX_TYPES]; ///< Column of each component or NO_COLUMN.
    };

    /** @brief Start of a page, followed by a version per column and the arrays. */
    struct Chunk {
        const ArchetypeLayout* layout         = nullptr;
        Chunk*                 previous_group = nullptr; ///< Chunks of the same group.
        Chunk*                 next_group     = nullptr;
        Chunk*                 previous_open  = nullptr; ///< Chunks with free rows of the same archetype and group.
        Chunk*                 next_open      = nullptr;
        u32                    count          = 0;
        u32                    index          = 0; ///< Position among all chunks of the world.
        u32                    entry          = 0; ///< Position in the archetype.
        u32                    group          = 0;
        bool                   is_open        = false;

        [[nodiscard]] byte* data() noexcept { return reinterpret_cast<byte*>(this); }
        [[nodiscard]] std::atomic<u32>* versions() noexcept { return reinterpret_cast<std::atomic<u32>*>(this + 1); }
        [[nodiscard]] Entity* entities() noexcept { return reinterpret_cast<Entity*>(data() + layout->entity_offset); }

        /** @brief Versions of single entities, or null if the column does not track them. */
        [[nodiscard]] u32* entity_versions(const Column& column) noexcept {
            return column.version_offset ? reinterpret_cast<u32*>(data() + column.version_offset) : nullptr;
        }

        [[nodiscard]] const Column* find_column(ComponentId component) const noexcept {
            const u8 column = layout->column_of[component];
            return column == NO_COLUMN ? nullptr : &layout->columns[column];
        }

        [[nodiscard]] std::atomic<u32>& version(const Column& column) noexcept {
            return versions()[&column - layout->columns];
        }
    };

    /** @brief Place of an entity. The chunk is null while the entity does not exist. */
    struct EntitySlot {
        Chunk* chunk      = nullptr;
        u32    row        = 0;
        u32    generation = 1;
    };

    /** @brief Whether a version is newer. Correct across an overflow of the counter. */
    [[nodiscard]] constexpr bool is_newer(u32 version, u32 reference) noexcept {
        return static_cast<i32>(version - reference) > 0;
    }

    /** @brief One message, inside a page. The record starts with the target, followed by the aligned value. */
    struct MessageRef {
        const byte* record = nullptr;
        u32         row    = 0; ///< Row of the target in its chunk.
    };

    /** @brief Rows of a chunk that one batch processes. */
    struct ChunkRange {
        Chunk*            chunk         = nullptr; ///< Null for messages of a query without component words.
        u32               begin         = 0;
        u32               end           = 0;
        const MessageRef* messages      = nullptr; ///< Replaces the rows in receiving systems.
        u32               message_count = 0;
    };

} // namespace wmoge::ecs::detail
