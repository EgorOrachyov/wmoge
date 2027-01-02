// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

/**
 * Four-lane registers F32x4, I32x4, U32x4 and Mask4 for kernels over many elements. Use them only as locals and
 * kernel parameters. Every backend provides the operations of the scalar reference in simd_scalar.inl.
 */
#if WG_ENABLE_SIMD && WG_HAS_SSE2
    #include <wmoge/math/simd_sse2.inl>
#elif WG_ENABLE_SIMD && WG_HAS_NEON
    #include <wmoge/math/simd_neon.inl>
#else
    #include <wmoge/math/simd_scalar.inl>
#endif
