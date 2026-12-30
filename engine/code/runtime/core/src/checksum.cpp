// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/core/checksum.hpp>

#define XXH_INLINE_ALL
#include <xxhash.h>

namespace wmoge {

    static_assert(XXH_VERSION_NUMBER == 804);

    u64 compute_checksum(Span<const byte> bytes) noexcept {
        return XXH3_64bits(bytes.data(), bytes.size());
    }

} // namespace wmoge
