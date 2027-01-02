// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/compression/compression.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/profile.hpp>

#include <algorithm>

static_assert(WG_BUILD_DEBUG + WG_BUILD_DEVELOPMENT + WG_BUILD_SHIPPING == 1);

namespace {

    /** Compress and restore one block to verify linkage with the engine and its private dependencies. */
    bool check_compression() {
        using namespace wmoge;
        using compression::Codec;

        alignas(Allocator::DEFAULT_ALIGNMENT) static byte workspace[32 * 1024];

        const byte source[256]{};
        byte       packed[128];
        byte       restored[256];

        const Result<usize> size = compression::compress(Codec::Lz4, source, packed, workspace);
        return size.is_ok()
               && compression::decompress(Codec::Lz4, Span<const byte>(packed).first(size.value()), restored).is_ok()
               && std::ranges::equal(source, restored);
    }

} // namespace

int main() {
    WG_PROFILE_THREAD("Build check");
    WG_PROFILE_FUNCTION();
    bool valid = false;
    {
        WG_PROFILE_SCOPE("Check compression linkage");
        valid = check_compression();
        WG_PROFILE_VALUE("Linkage verified", valid);
    }
    WG_PROFILE_FRAME();
    return valid ? 0 : 1;
}
