// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::ecs {

    /**
     * @brief Values of one component for all entities of a block.
     *
     * References are 64-bit fields that hold a one-based index, or zero for null. Offsets are bytes from the start of
     * the component.
     */
    struct EntityColumn {
        StringId         component;
        Span<const byte> values;            ///< One component after another. Empty for a tag or for default values.
        Span<const u32>  entity_references; ///< Offsets of fields that refer to an entity of the same blocks.
        Span<const u32>  asset_references;  ///< Offsets of fields that refer to an asset handle.
    };

    /** @brief Entities with the same components. Missing companions get their default values. */
    struct EntityBlock {
        u32                      entity_count = 0;
        Span<const EntityColumn> columns;
    };

    /** @brief Entities that are created together. Entity references count through all blocks in order. */
    struct EntityPrefab {
        Span<const EntityBlock> blocks;
        Span<const u64>         asset_handles; ///< Bits of the handles that replace asset references.
    };

} // namespace wmoge::ecs
