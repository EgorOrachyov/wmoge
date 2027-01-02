// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <string_view>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace wmoge::platform::native {

    /** @brief Native path capacity including the terminator, matching the file system limit of the engine. */
    inline constexpr usize MAX_PATH_SIZE = 1025;

    /** @brief Keep stack available on the current thread for reporting its own overflow. */
    void reserve_fault_stack() noexcept;

    Result<std::wstring_view> to_wide(StringView text, Span<wchar_t> buffer) noexcept;
    Result<StringView> from_wide(std::wstring_view text, Span<char> buffer) noexcept;

} // namespace wmoge::platform::native
