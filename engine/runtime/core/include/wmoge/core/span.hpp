// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <span>

namespace wmoge {

    template<typename T, usize Extent = std::dynamic_extent>
    using Span = std::span<T, Extent>;

} // namespace wmoge
