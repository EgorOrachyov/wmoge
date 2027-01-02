// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace app {
        class ApplicationContext;
        struct ProjectInfo;
    } // namespace app

    /** @brief Lent by `app::run`, like the allocator, command line, file system, settings and type registry. */
    template<>
    struct di::ServiceTraits<app::ApplicationContext> {
        static constexpr StringView NAME = "app.context";
    };

    template<>
    struct di::ServiceTraits<app::ProjectInfo> {
        static constexpr StringView NAME = "app.project";
    };

} // namespace wmoge
