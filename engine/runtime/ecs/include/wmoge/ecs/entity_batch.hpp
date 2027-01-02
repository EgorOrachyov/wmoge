// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/ecs/entity_block.hpp>
#include <wmoge/ecs/storage.hpp>

#include <atomic>
#include <utility>

namespace wmoge::ecs {

    class World;

    /** @brief Entities to prepare outside the world. The blocks must stay valid until they are filled. */
    struct EntityBatchDesc {
        Span<const EntityBlock> blocks;
        EntityGroup             group;
    };

    /**
     * @brief Entities in chunks of their own, which nobody else sees before World::commit.
     * Pass it to World::commit or World::cancel. Dropping an open batch is fatal.
     */
    class EntityBatch {
    public:
        EntityBatch(EntityBatch&& other) noexcept
            : m_world(std::exchange(other.m_world, nullptr)),
              m_desc(other.m_desc),
              m_entities(std::move(other.m_entities)),
              m_chunks(std::move(other.m_chunks)),
              m_blocks(std::move(other.m_blocks)),
              m_committed_chunks(other.m_committed_chunks),
              m_committed_entities(other.m_committed_entities),
              m_filled_count(other.m_filled_count.load(std::memory_order_relaxed)) {}

        WG_ENGINE_API ~EntityBatch();

        EntityBatch& operator=(EntityBatch&&) = delete;

        /** @brief Whether the batch still has to be committed or cancelled. */
        [[nodiscard]] bool is_open() const noexcept { return m_world != nullptr; }
        [[nodiscard]] usize get_block_count() const noexcept { return m_desc.blocks.size(); }

        /** @brief Final identities of all entities, in the order of the blocks. */
        [[nodiscard]] Span<const Entity> get_entities() const noexcept { return m_entities.as_span(); }

        /**
         * @brief Copy a block and resolve its references. Fill each block once, from any thread.
         * Returns CorruptData if a reference is out of range. Cancel the batch in this case.
         */
        [[nodiscard]] WG_ENGINE_API Status fill(usize block_index, Span<const u64> asset_handles = {}) noexcept;

    private:
        friend class World;

        struct Block {
            const detail::ArchetypeLayout* layout       = nullptr;
            u32                            first_entity = 0;
            u32                            first_chunk  = 0;
        };

        EntityBatch(World& world, const EntityBatchDesc& desc, Allocator& allocator) noexcept
            : m_world(&world),
              m_desc(desc),
              m_entities(allocator),
              m_chunks(allocator),
              m_blocks(allocator) {}

        World*                m_world;
        EntityBatchDesc       m_desc;
        Array<Entity>         m_entities;
        Array<detail::Chunk*> m_chunks;
        Array<Block>          m_blocks;
        u32                   m_committed_chunks   = 0;
        u32                   m_committed_entities = 0;
        std::atomic<usize>    m_filled_count{0};
    };

} // namespace wmoge::ecs
