// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/checksum.hpp>

#define XXH_INLINE_ALL
#include <xxhash.h>

#include <cstring>

namespace wmoge {

    static_assert(XXH_VERSION_NUMBER == 804);

    u64 compute_checksum(Span<const byte> bytes) noexcept {
        return XXH3_64bits(bytes.data(), bytes.size());
    }

    Fingerprint compute_fingerprint(Span<const byte> bytes) noexcept {
        XXH128_canonical_t canonical;
        XXH128_canonicalFromHash(&canonical, XXH3_128bits(bytes.data(), bytes.size()));
        Fingerprint result;
        static_assert(sizeof(result) == sizeof(canonical));
        std::memcpy(result.data(), &canonical, sizeof(result));
        return result;
    }

} // namespace wmoge
