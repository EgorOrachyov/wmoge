// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/di/service_lifecycle.hpp>

#include "diagnostics_internal.hpp"

#include <wmoge/core/try.hpp>

namespace wmoge::di {

    Status ServiceLifecycle::initialize(const ServiceRegistry& registry, ServiceContainer& container) noexcept {
        WG_VERIFY(!m_started && !container.m_running, "Service lifecycle runs once");
        WG_VERIFY(container.m_registry == &registry && registry.m_sealed, "Pass the registry that built the container");

        usize count = 0;
        for (const auto& instance : container.m_instances) {
            if (registry.m_bindings[instance.binding].initialize) {
                ++count;
            }
        }
        WG_TRY(m_attempted.try_reserve(count, WG_ALLOC_META("service lifecycle")));

        m_started           = true;
        m_container         = &container;
        container.m_running = true;
        for (const auto& instance : container.m_instances) {
            const auto& binding = registry.m_bindings[instance.binding];
            if (!binding.initialize) {
                continue;
            }

            m_attempted.push_back({instance.object, binding.shutdown});
            const Status status = binding.initialize(instance.object, binding.descriptor);
            if (!status) {
                WG_LOG_ERROR(
                    LOG_DI,
                    "Service initialization failed: {}\n  {}, registered{}",
                    status,
                    binding.key.name,
                    detail::describe_origin(binding.origin)
                );
                shutdown();
                return status;
            }
        }
        return StatusCode::Ok;
    }

    void ServiceLifecycle::shutdown() noexcept {
        while (!m_attempted.empty()) {
            const Attempt attempt = m_attempted.back();
            m_attempted.pop_back();
            attempt.shutdown(attempt.object);
        }

        m_attempted.release();
        if (m_container) {
            m_container->m_running = false;
            m_container            = nullptr;
        }
    }

} // namespace wmoge::di
