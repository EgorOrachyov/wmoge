// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

/** @brief Size and colors of the menu. Colors hold alpha, blue, green and red from the highest bits. */
namespace wmoge::debug_ui::style {

    inline constexpr u32 LETTER_WIDTH  = 8;
    inline constexpr u32 LETTER_HEIGHT = 16;
    inline constexpr u32 COLUMNS       = 64; ///< Width of every panel.
    inline constexpr u32 VALUE_COLUMN  = 34;

    inline constexpr u32 BACKGROUND          = 0xD8201C18;
    inline constexpr u32 TITLE_BACKGROUND    = 0xF0604020;
    inline constexpr u32 SELECTED_BACKGROUND = 0xF0905828;
    inline constexpr u32 WATCHED_BACKGROUND  = 0xD8483828;
    inline constexpr u32 TEXT                = 0xFFC8C8C8;
    inline constexpr u32 HEADING             = 0xFF60C8F0;
    inline constexpr u32 CONTROL             = 0xFFFFFFFF;
    inline constexpr u32 VALUE               = 0xFFA0F0A0;
    inline constexpr u32 HINT                = 0xFF909090;
    inline constexpr u32 WARNING             = 0xFF6080FF;

} // namespace wmoge::debug_ui::style
