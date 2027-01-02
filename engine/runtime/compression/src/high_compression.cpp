// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/compression/high_compression.hpp>

#if WG_ENABLE_NON_RETAIL
    #include <wmoge/core/profile.hpp>

    #include "block_internal.hpp"

    #include <lz4hc.hpp>

namespace wmoge::compression {

    static_assert(alignof(LZ4_streamHC_t) <= Allocator::DEFAULT_ALIGNMENT);

    u32 get_high_compression_version() noexcept {
        return LZ4_VERSION_NUMBER * 100 + LZ4HC_CLEVEL_MAX;
    }

    usize get_high_workspace_size(Codec codec) noexcept {
        return codec == Codec::Lz4 ? sizeof(LZ4_streamHC_t) : 0;
    }

    Result<usize>
    compress_high(Codec codec, Span<const byte> source, Span<byte> destination, Span<byte> workspace) noexcept {
        WG_PROFILE_FUNCTION();
        return detail::compress_block(
            codec,
            source,
            destination,
            workspace,
            get_high_workspace_size(codec),
            [](void* state, const char* src, char* dst, int src_size, int capacity) noexcept {
                return LZ4_compress_HC_extStateHC(state, src, dst, src_size, capacity, LZ4HC_CLEVEL_MAX);
            }
        );
    }

} // namespace wmoge::compression
#endif
