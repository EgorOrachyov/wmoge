// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::platform {

    /** @brief Base folders shared by all applications. Append the application name before use. */
    enum class KnownFolder : u8 {
        Executable, ///< Folder containing the running executable.
        UserData,   ///< Persistent user files, e.g. saves and settings.
        UserCache,  ///< Rebuildable user files.
        Temporary,  ///< Files the OS may delete.
    };

    /**
     * @brief Write an absolute UTF-8 path with forward slashes and no trailing slash, except for a root.
     * The view borrows the buffer, which includes a terminator. A small buffer yields OutOfCapacity.
     * Never creates the folder.
     */
    [[nodiscard]] WG_ENGINE_API Result<StringView> get_known_path(KnownFolder folder, Span<char> buffer) noexcept;

    /**
     * @brief Resolve a path given by the user against the working directory and write it like `get_known_path`.
     * The result does not need to exist.
     */
    [[nodiscard]] WG_ENGINE_API Result<StringView> get_absolute_path(StringView path, Span<char> buffer) noexcept;

} // namespace wmoge::platform
