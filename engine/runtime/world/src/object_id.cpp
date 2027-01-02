// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/world/object_id.hpp>

#include <wmoge/core/checksum.hpp>

#include <algorithm>
#include <array>
#include <bit>

namespace wmoge::world {

    ObjectId make_object_id(const Uuid& parent, Span<const u64> path) noexcept {
        Uuid id = parent;
        for (const u64 node : path) {
            std::array<byte, 24> data{};
            std::ranges::copy(std::as_bytes(Span<const u8>(id.bytes)), data.begin());
            for (u32 i = 0; i < 8; ++i) {
                data[16 + i] = static_cast<byte>(node >> (8 * i));
            }

            id = std::bit_cast<Uuid>(compute_fingerprint(data));
        }

        return ObjectId(id);
    }

} // namespace wmoge::world
