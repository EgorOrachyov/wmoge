// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::asset {

    /** @brief Start of a `.wgpak` file. The compressed blocks follow. */
    struct PackageHeader {
        Fingerprint fingerprint{}; ///< Identifies the build that wrote the package.
    };

    inline constexpr usize PACKAGE_HEADER_SIZE = 32;

    /** @brief Original size of all blocks of a piece except its last one. */
    inline constexpr usize PACKAGE_BLOCK_SIZE = usize{256} * 1024;

    WG_ENGINE_API void write_package_header(const PackageHeader& header, Span<byte, PACKAGE_HEADER_SIZE> out) noexcept;

    /** @brief Return CorruptData for other files and VersionMismatch for an unknown format version. */
    [[nodiscard]] WG_ENGINE_API Status
    read_package_header(Span<const byte, PACKAGE_HEADER_SIZE> bytes, PackageHeader& out_header) noexcept;

} // namespace wmoge::asset
