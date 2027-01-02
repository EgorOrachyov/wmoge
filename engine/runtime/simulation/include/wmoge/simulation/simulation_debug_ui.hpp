// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>

namespace wmoge::di {

    class ServiceRegistry;

} // namespace wmoge::di

namespace wmoge::simulation {

#if WG_ENABLE_NON_RETAIL
    /** @brief Add a debug panel in which the light groups of all worlds can be dimmed. */
    WG_ENGINE_API void register_debug_ui(di::ServiceRegistry& registry);
#endif

} // namespace wmoge::simulation
