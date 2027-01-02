// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/di/service_container.hpp>

namespace wmoge::di {

    /**
     * @brief Runs lifecycle hooks separately from object lifetime.
     * Declare it after the container so that destruction shuts services down before destroying them.
     */
    class ServiceLifecycle {
    public:
        explicit ServiceLifecycle(Allocator& allocator) noexcept
            : m_attempted(allocator) {}

        ~ServiceLifecycle() { shutdown(); }

        ServiceLifecycle(const ServiceLifecycle&)            = delete;
        ServiceLifecycle& operator=(const ServiceLifecycle&) = delete;

        /**
         * @brief Initialize services in construction order. Each lifecycle runs once.
         * The first failure shuts down every attempted service in reverse and is returned unchanged.
         */
        WG_ENGINE_API Status initialize(const ServiceRegistry& registry, ServiceContainer& container) noexcept;

        /** @brief Stop all attempted services in reverse order. Repeated calls do nothing. */
        WG_ENGINE_API void shutdown() noexcept;

    private:
        struct Attempt {
            void*                     object   = nullptr;
            detail::Binding::Shutdown shutdown = nullptr;
        };

        Array<Attempt>    m_attempted;
        ServiceContainer* m_container = nullptr; ///< Container with running services.
        bool              m_started   = false;
    };

} // namespace wmoge::di
