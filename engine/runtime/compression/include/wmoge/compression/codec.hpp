// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

namespace wmoge::compression {

    /** @brief Block format stored with the data. Values are persistent, so never change or reuse one. */
    enum class Codec : u8 {
        None = 0, ///< Uncompressed bytes.
        Lz4  = 1, ///< One LZ4 block without a header or size.
    };

    /** @brief Largest original size of one block. */
    inline constexpr usize MAX_BLOCK_SIZE = usize{64} * 1024 * 1024;

} // namespace wmoge::compression
