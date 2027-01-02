// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/di/service_binding.hpp>

namespace wmoge::di {

    extern LogCategory LOG_DI;

    namespace detail {

        using OriginText = FixedString<128>;

        /** @brief Format " at file.cpp:14", or nothing when origins are omitted. */
        [[nodiscard]] OriginText describe_origin(const ServiceOrigin& origin) noexcept;

    } // namespace detail

} // namespace wmoge::di
