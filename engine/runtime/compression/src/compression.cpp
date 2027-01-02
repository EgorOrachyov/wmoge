// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/compression/compression.hpp>
#include <wmoge/core/profile.hpp>

#include "block_internal.hpp"

#include <lz4.hpp>

namespace wmoge::compression {

    static_assert(LZ4_VERSION_NUMBER == 10904);
    static_assert(LZ4_COMPRESSBOUND(MAX_BLOCK_SIZE) > MAX_BLOCK_SIZE);
    static_assert(alignof(LZ4_stream_t) <= Allocator::DEFAULT_ALIGNMENT);

    Status decompress(Codec codec, Span<const byte> source, Span<byte> destination) noexcept {
        WG_PROFILE_FUNCTION();
        WG_ASSERT(detail::is_disjoint(source, destination), "Source and destination overlap");

        switch (codec) {
            case Codec::None:
                if (source.size() != destination.size() || source.size() > MAX_BLOCK_SIZE) {
                    return StatusCode::CorruptData;
                }
                detail::copy_block(source, destination);
                return StatusCode::Ok;

            case Codec::Lz4: {
                // Sizes come from stored data. Check them before narrowing to int.
                if (source.empty() || source.size() > LZ4_COMPRESSBOUND(MAX_BLOCK_SIZE) || destination.empty()
                    || destination.size() > MAX_BLOCK_SIZE) {
                    return StatusCode::CorruptData;
                }
                const int size     = static_cast<int>(destination.size());
                const int restored = LZ4_decompress_safe(
                    reinterpret_cast<const char*>(source.data()),
                    reinterpret_cast<char*>(destination.data()),
                    static_cast<int>(source.size()),
                    size
                );
                return restored == size ? StatusCode::Ok : StatusCode::CorruptData;
            }
        }
        return StatusCode::VersionMismatch;
    }

    Result<usize> get_max_compressed_size(Codec codec, usize size) noexcept {
        switch (codec) {
            case Codec::None:
                if (size > MAX_BLOCK_SIZE) {
                    return StatusCode::InvalidArgument;
                }
                return size;

            case Codec::Lz4:
                if (size == 0 || size > MAX_BLOCK_SIZE) {
                    return StatusCode::InvalidArgument;
                }
                return static_cast<usize>(LZ4_COMPRESSBOUND(size));
        }
        return StatusCode::VersionMismatch;
    }

    usize get_workspace_size(Codec codec) noexcept {
        return codec == Codec::Lz4 ? sizeof(LZ4_stream_t) : 0;
    }

    Result<usize>
    compress(Codec codec, Span<const byte> source, Span<byte> destination, Span<byte> workspace) noexcept {
        WG_PROFILE_FUNCTION();
        return detail::compress_block(
            codec,
            source,
            destination,
            workspace,
            get_workspace_size(codec),
            [](void* state, const char* src, char* dst, int src_size, int capacity) noexcept {
                constexpr int DEFAULT_ACCELERATION = 1;
                return LZ4_compress_fast_extState(state, src, dst, src_size, capacity, DEFAULT_ACCELERATION);
            }
        );
    }

} // namespace wmoge::compression
