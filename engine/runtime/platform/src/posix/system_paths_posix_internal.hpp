// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>

namespace wmoge::platform::native {

    /** @brief Join an absolute base and a suffix, validate UTF-8 and drop a trailing slash. */
    Result<StringView> write_path(StringView base, StringView suffix, Span<char> buffer) noexcept;

    /** @brief Write a path below the home folder. */
    Result<StringView> write_home_path(StringView suffix, Span<char> buffer) noexcept;

    /** @brief Value of an environment variable holding an absolute path, otherwise empty. */
    StringView get_path_variable(const char* name) noexcept;

    /** @brief Write the folder of an absolute executable path. */
    Result<StringView> write_executable_folder(StringView executable, Span<char> buffer) noexcept;

} // namespace wmoge::platform::native
