// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/compression/compression.hpp>
#include <wmoge/core/alignment.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/memory/allocator.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::compression::detail {

    [[nodiscard]] inline bool is_disjoint(Span<const byte> a, Span<const byte> b) noexcept {
        const auto a_begin = reinterpret_cast<uptr>(a.data());
        const auto b_begin = reinterpret_cast<uptr>(b.data());
        return a.empty() || b.empty() || a_begin + a.size() <= b_begin || b_begin + b.size() <= a_begin;
    }

    /** @brief Copy an uncompressed block. The caller has checked that it fits. */
    inline void copy_block(Span<const byte> source, Span<byte> destination) noexcept {
        if (!source.empty()) {
            std::memcpy(destination.data(), source.data(), source.size());
        }
    }

    /**
     * @brief Shared contract of both compressors around the LZ4 encoder.
     *
     * The encoder takes (state, source, destination, source size, capacity) and returns zero if the output does not fit.
     */
    template<typename Encoder>
    [[nodiscard]] Result<usize> compress_block(
        Codec            codec,
        Span<const byte> source,
        Span<byte>       destination,
        Span<byte>       workspace,
        usize            workspace_size,
        Encoder&&        encoder
    ) noexcept {
        const Result<usize> max_size = get_max_compressed_size(codec, source.size());
        if (max_size.is_error()) {
            return max_size.status();
        }
        WG_ASSERT(is_disjoint(source, destination), "Source and destination overlap");

        if (codec == Codec::None) {
            if (destination.size() < source.size()) {
                return StatusCode::OutOfCapacity;
            }
            copy_block(source, destination);
            return source.size();
        }

        if (workspace.size() < workspace_size || !is_aligned(workspace.data(), Allocator::DEFAULT_ALIGNMENT)) {
            return StatusCode::InvalidArgument;
        }
        WG_ASSERT(is_disjoint(source, workspace), "Source and workspace overlap");
        WG_ASSERT(is_disjoint(destination, workspace), "Destination and workspace overlap");
        if (destination.empty()) {
            return StatusCode::OutOfCapacity;
        }

        // The block limit keeps both sizes within int.
        const int written = encoder(
            workspace.data(),
            reinterpret_cast<const char*>(source.data()),
            reinterpret_cast<char*>(destination.data()),
            static_cast<int>(source.size()),
            static_cast<int>(std::min(destination.size(), max_size.value()))
        );
        if (written <= 0) {
            return StatusCode::OutOfCapacity;
        }
        return static_cast<usize>(written);
    }

} // namespace wmoge::compression::detail
