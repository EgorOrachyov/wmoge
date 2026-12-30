// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/compression/build_check.hpp>
#include <wmoge/core/profile.hpp>

#include <lz4.hpp>

#if defined(_MSC_VER)
    #if defined(_CPPUNWIND) || defined(_CPPRTTI)
        #error WMOGE requires exceptions and native RTTI to be disabled
    #endif
#elif defined(__cpp_exceptions) || defined(__cpp_rtti)
    #error WMOGE requires exceptions and native RTTI to be disabled
#endif

namespace wmoge::compression {

    bool build_check() noexcept {
        WG_PROFILE_FUNCTION();
        return LZ4_versionNumber() == LZ4_VERSION_NUMBER;
    }

} // namespace wmoge::compression
