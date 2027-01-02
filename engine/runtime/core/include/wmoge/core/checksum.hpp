// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>

#include <array>

namespace wmoge {

    /** @brief Seed-zero XXH3 checksum of stored bytes for accidental corruption detection. */
    [[nodiscard]] WG_ENGINE_API u64 compute_checksum(Span<const byte> bytes) noexcept;

    /** @brief 128-bit hash that identifies content, for example in caches and builds. */
    using Fingerprint = std::array<u8, 16>;

    /** @brief Seed-zero XXH3-128 hash in canonical byte order. It does not protect against deliberate collisions. */
    [[nodiscard]] WG_ENGINE_API Fingerprint compute_fingerprint(Span<const byte> bytes) noexcept;

} // namespace wmoge
