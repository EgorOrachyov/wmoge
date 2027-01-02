// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::serialization {

    /** @brief Alignment of the memory that receives a cooked file. */
    inline constexpr usize COOKED_FILE_ALIGNMENT = 64;

    /** @brief Return the size of the file with this cooked block, or zero if the block has no valid header. */
    [[nodiscard]] WG_ENGINE_API usize get_cooked_file_size(Span<const byte> block) noexcept;

    /** @brief Write the file header and the block to the start of the destination. */
    [[nodiscard]] WG_ENGINE_API Status write_cooked_file(Span<const byte> block, Span<byte> destination) noexcept;

    /**
     * @brief Check header, size and checksum of a whole file and return the block inside the same memory.
     * Open the block with `schema::open_block`, which checks its contents.
     */
    [[nodiscard]] WG_ENGINE_API Result<Span<byte>> open_cooked_file(Span<byte> memory) noexcept;

} // namespace wmoge::serialization
