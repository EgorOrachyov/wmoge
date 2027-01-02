// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/compression/compression.hpp>
#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL
namespace wmoge::compression {

    /** @brief Number that changes whenever `compress_high` may produce other bytes, for cache keys. */
    [[nodiscard]] WG_ENGINE_API u32 get_high_compression_version() noexcept;

    /** @brief Workspace bytes for compress_high, aligned to DEFAULT_ALIGNMENT. Zero if the codec needs none. */
    [[nodiscard]] WG_ENGINE_API usize get_high_workspace_size(Codec codec) noexcept;

    /**
     * @brief Compress one block densely and much more slowly, for cooking. Shipping excludes it.
     *
     * Follows the contract of compress and produces the same format. Uses about 64 KiB of stack.
     */
    [[nodiscard]] WG_ENGINE_API Result<usize>
    compress_high(Codec codec, Span<const byte> source, Span<byte> destination, Span<byte> workspace) noexcept;

} // namespace wmoge::compression
#endif
