// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/compression/high_compression.hpp>
#include <wmoge/math/random.hpp>

#include <vector>

namespace wmoge::compression::test {

    using Bytes = std::vector<byte>;

    /** @brief Repetitive data with variation, so both compressors find matches of many lengths. */
    inline Bytes make_compressible(usize size) {
        Random random(size, 1);
        Bytes  data(size);
        for (usize i = 0; i < size;) {
            const u32  run     = 1 + random.next_u32(300);
            const bool copy    = i > 0 && random.next_u32(4) != 0;
            const u32  back    = copy ? 1 + random.next_u32(static_cast<u32>(i < 4096 ? i : 4096)) : 0;
            const u32  literal = random.next_u32(64);
            for (u32 j = 0; j < run && i < size; ++j, ++i) {
                data[i] = copy ? data[i - back] : static_cast<byte>(literal + j % 7);
            }
        }
        return data;
    }

    inline Bytes make_noise(usize size) {
        Random random(size, 2);
        Bytes  data(size);
        for (byte& value : data) {
            value = static_cast<byte>(random.next_u32(256));
        }
        return data;
    }

    /** @brief One compressor with its workspace query, so tests cover every compressor of the build. */
    struct Compressor {
        const char* name;
        usize (*get_workspace)(Codec) noexcept;
        Result<usize> (*run)(Codec, Span<const byte>, Span<byte>, Span<byte>) noexcept;
    };

    inline constexpr Compressor COMPRESSORS[] = {
        {"compress", get_workspace_size, compress},
#if WG_ENABLE_NON_RETAIL
        {"compress_high", get_high_workspace_size, compress_high},
#endif
    };

    /** @brief Compress into an exactly sized buffer, or return an empty one on failure. */
    inline Bytes pack(const Compressor& compressor, Codec codec, const Bytes& source) {
        Bytes               workspace(compressor.get_workspace(codec));
        Bytes               packed(get_max_compressed_size(codec, source.size()).value());
        const Result<usize> size = compressor.run(codec, source, packed, workspace);
        if (size.is_error()) {
            return {};
        }
        return Bytes(packed.begin(), packed.begin() + static_cast<isize>(size.value()));
    }

} // namespace wmoge::compression::test
