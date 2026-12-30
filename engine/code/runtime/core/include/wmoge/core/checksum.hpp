// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>

namespace wmoge {

    /** @brief Seed-zero XXH3 checksum of stored bytes for accidental corruption detection. */
    [[nodiscard]] WG_ENGINE_API u64 compute_checksum(Span<const byte> bytes) noexcept;

} // namespace wmoge
