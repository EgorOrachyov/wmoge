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

namespace wmoge::io {

    /** @brief Limit of virtual and native paths in UTF-8 bytes, without a terminator. */
    inline constexpr usize MAX_PATH_SIZE = 1'024;

    /** @brief Limit of root names in bytes. */
    inline constexpr usize MAX_ROOT_NAME_SIZE = 63;

    /** @brief Views into a valid virtual path. The location is empty for the root folder itself. */
    struct PathParts {
        StringView root;
        StringView location; ///< Relative to the root, without a leading slash.
    };

    /** @brief Whether the name uses only lowercase letters, digits and underscores and starts with a letter. */
    [[nodiscard]] WG_ENGINE_API bool is_valid_root_name(StringView name) noexcept;

    /** @brief Validate a path such as "user:/saves/slot_1.sav" and split it. Return InvalidArgument if malformed. */
    [[nodiscard]] WG_ENGINE_API Result<PathParts> split_path(StringView path) noexcept;

    [[nodiscard]] WG_ENGINE_API bool is_valid_path(StringView path) noexcept;

    /**
     * @brief Append a relative location to a virtual path and validate the result.
     * The view borrows the buffer, which includes a terminator. A small buffer yields OutOfCapacity.
     */
    [[nodiscard]] WG_ENGINE_API Result<StringView>
    join_path(StringView base, StringView location, Span<char> buffer) noexcept;

    /** @brief Last segment of a valid path, empty for a root folder. */
    [[nodiscard]] WG_ENGINE_API StringView get_file_name(StringView path) noexcept;

    /** @brief Folder that contains a valid path. A root folder is its own parent. */
    [[nodiscard]] WG_ENGINE_API StringView get_parent_path(StringView path) noexcept;

    /** @brief Text after the last period of the file name. Empty without one or if it starts the name. */
    [[nodiscard]] WG_ENGINE_API StringView get_extension(StringView path) noexcept;

} // namespace wmoge::io
