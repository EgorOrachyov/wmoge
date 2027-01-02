// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/compression/codec.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>

namespace wmoge::compression {

    /**
     * @brief Restore one block. Malformed data never causes access outside the spans.
     *
     * The destination size must equal the original size exactly. On failure its contents are unspecified.
     * The spans must not overlap. The destination is also read, so avoid uncached memory.
     *
     * @return VersionMismatch for an unknown codec, CorruptData for data or sizes that do not form a valid block.
     */
    [[nodiscard]] WG_ENGINE_API Status
    decompress(Codec codec, Span<const byte> source, Span<byte> destination) noexcept;

    /** @brief Destination size that suffices for any block of the given original size with either compressor. */
    [[nodiscard]] WG_ENGINE_API Result<usize> get_max_compressed_size(Codec codec, usize size) noexcept;

    /** @brief Workspace bytes for compress, aligned to DEFAULT_ALIGNMENT. Zero if the codec needs none. */
    [[nodiscard]] WG_ENGINE_API usize get_workspace_size(Codec codec) noexcept;

    /**
     * @brief Compress one block quickly and return its size.
     *
     * The spans must not overlap. A larger workspace is accepted and its previous contents do not matter.
     *
     * @return OutOfCapacity if the output does not fit, an ordinary result for data that does not shrink.
     *         VersionMismatch for an unknown codec, InvalidArgument for an unsupported size or unsuitable workspace.
     */
    [[nodiscard]] WG_ENGINE_API Result<usize>
    compress(Codec codec, Span<const byte> source, Span<byte> destination, Span<byte> workspace) noexcept;

} // namespace wmoge::compression
