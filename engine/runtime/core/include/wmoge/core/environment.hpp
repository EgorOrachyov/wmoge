// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#if defined(_WIN32)
    #define WG_PLATFORM_WINDOWS 1
#else
    #define WG_PLATFORM_WINDOWS 0
#endif

#if defined(__linux__) && !defined(__ANDROID__)
    #define WG_PLATFORM_LINUX 1
#else
    #define WG_PLATFORM_LINUX 0
#endif

#if defined(__APPLE__) && defined(__MACH__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__)
    #define WG_PLATFORM_MACOS 1
#else
    #define WG_PLATFORM_MACOS 0
#endif

#if WG_PLATFORM_WINDOWS + WG_PLATFORM_LINUX + WG_PLATFORM_MACOS != 1
    #error WMOGE requires Windows, Linux or macOS
#endif

#if (defined(_M_X64) || defined(__x86_64__)) && !defined(_M_ARM64EC)
    #define WG_ARCH_X64 1
#else
    #define WG_ARCH_X64 0
#endif

#if defined(_M_ARM64) || defined(__aarch64__)
    #define WG_ARCH_ARM64 1
#else
    #define WG_ARCH_ARM64 0
#endif

#if WG_ARCH_X64 + WG_ARCH_ARM64 != 1 || defined(_M_ARM64EC) || defined(__ILP32__)
    #error WMOGE requires a native 64-bit x64 or ARM64 target
#endif

#if defined(__clang__)
    #define WG_COMPILER_CLANG 1
    #define WG_COMPILER_MSVC  0
    #define WG_COMPILER_GCC   0
#elif defined(_MSC_VER)
    #define WG_COMPILER_CLANG 0
    #define WG_COMPILER_MSVC  1
    #define WG_COMPILER_GCC   0
#elif defined(__GNUC__)
    #define WG_COMPILER_CLANG 0
    #define WG_COMPILER_MSVC  0
    #define WG_COMPILER_GCC   1
#else
    #error Unsupported WMOGE compiler
#endif

#if WG_COMPILER_CLANG && defined(__apple_build_version__)
    #define WG_COMPILER_APPLE_CLANG 1
#else
    #define WG_COMPILER_APPLE_CLANG 0
#endif

#if defined(_MSC_VER)
    #define WG_ABI_MSVC     1
    #define WG_ABI_ITANIUM  0
    #define WG_FORCE_INLINE __forceinline
    #define WG_NO_INLINE    __declspec(noinline)
    #define WG_RESTRICT     __restrict
#else
    #define WG_ABI_MSVC     0
    #define WG_ABI_ITANIUM  1
    #define WG_FORCE_INLINE inline __attribute__((always_inline))
    #define WG_NO_INLINE    __attribute__((noinline))
    #define WG_RESTRICT     __restrict__
#endif

#if WG_PLATFORM_WINDOWS != WG_ABI_MSVC || WG_PLATFORM_MACOS != WG_COMPILER_APPLE_CLANG
    #error Unsupported WMOGE platform, compiler and ABI combination
#endif

// Instruction availability in this translation unit, independent of runtime dispatch.
#if defined(__SSE2__) || (WG_COMPILER_MSVC && WG_ARCH_X64)
    #define WG_HAS_SSE2 1
#else
    #define WG_HAS_SSE2 0
#endif

#if defined(__ARM_NEON) || defined(__ARM_NEON__) || (WG_COMPILER_MSVC && WG_ARCH_ARM64)
    #define WG_HAS_NEON 1
#else
    #define WG_HAS_NEON 0
#endif

#if defined(__AVX2__)
    #define WG_HAS_AVX2 1
#else
    #define WG_HAS_AVX2 0
#endif

#if WG_COMPILER_MSVC
    #define WG_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
    #define WG_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif
