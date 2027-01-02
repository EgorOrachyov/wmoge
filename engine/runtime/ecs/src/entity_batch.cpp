// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/entity_batch.hpp>

#include "world_state_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/ecs/world.hpp>

namespace wmoge::ecs {

    EntityBatch::~EntityBatch() {
        WG_VERIFY(!m_world, "Commit or cancel an entity batch before its destruction");
    }

    Status EntityBatch::fill(usize block_index, Span<const u64> asset_handles) noexcept {
        WG_VERIFY(m_world && block_index < m_blocks.size(), "The entity batch has no such block");
        const EntityBlock& source   = m_desc.blocks[block_index];
        const Block&       block    = m_blocks[block_index];
        const Registry&    registry = m_world->get_definition().get_registry();
        u32                chunk    = block.first_chunk;
        for (u32 first = 0; first < source.entity_count; ++chunk) {
            detail::Chunk& target = *m_chunks[chunk];
            WG_TRY(
                detail::
                    copy_block(registry, source, first, target.count, target, 0, m_entities.as_span(), asset_handles)
            );
            for (u32 row = 0; row < target.count; ++row) {
                target.entities()[row] = m_entities[block.first_entity + first + row];
            }

            first += target.count;
        }

        m_filled_count.fetch_add(1, std::memory_order_release);
        return StatusCode::Ok;
    }

} // namespace wmoge::ecs
