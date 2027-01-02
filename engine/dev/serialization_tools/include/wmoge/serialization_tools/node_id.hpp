// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>

namespace wmoge::serialization_tools {

    /** @brief Store the number of a node in an `entity` field. UUIDs of any version never look like this. */
    [[nodiscard]] constexpr Uuid make_node_id(u64 node) noexcept {
        Uuid id;
        for (u32 i = 0; i < 8; ++i) {
            id.bytes[15 - i] = static_cast<u8>(node >> (8 * i));
        }

        return id;
    }

    /** @brief Return the number of a node, or zero for another ID. */
    [[nodiscard]] constexpr u64 get_node_id(const Uuid& id) noexcept {
        u64 node = 0;
        for (u32 i = 0; i < 16; ++i) {
            if (i < 8 && id.bytes[i]) {
                return 0;
            }

            node = node << 8 | id.bytes[i];
        }

        return node;
    }

} // namespace wmoge::serialization_tools
