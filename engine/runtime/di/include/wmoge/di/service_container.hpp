// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/di/service_registry.hpp>

namespace wmoge::di {

#if WG_ENABLE_NON_RETAIL
    /** @brief Inspection record of one service. Views borrow the container. */
    struct ServiceNode {
        StringView      name;             ///< Contract name.
        ServiceOrigin   origin;           ///< Registration site.
        Span<const u32> dependencies;     ///< Indices of the dependency nodes. Absent optional services are omitted.
        bool            external = false; ///< Borrowed instance, owned outside the container.
    };
#endif

    /**
     * @brief Owns one instance per required service at a stable address.
     * The allocator and borrowed instances outlive the container. Never pass the container to a service.
     */
    class ServiceContainer {
    public:
        explicit ServiceContainer(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_instances(allocator),
              m_roots(allocator)
#if WG_ENABLE_NON_RETAIL
              ,
              m_nodes(allocator),
              m_edges(allocator)
#endif
        {
        }

        ~ServiceContainer() { destroy(); }

        ServiceContainer(const ServiceContainer&)            = delete;
        ServiceContainer& operator=(const ServiceContainer&) = delete;

        /**
         * @brief Validate the registrations and construct every service reachable from a root.
         * Success seals the registry. Failure logs every finding and leaves the container empty.
         */
        WG_ENGINE_API Status construct(ServiceRegistry& registry) noexcept;

        /** @brief Destroy services in reverse construction order. Shut down their lifecycle first. */
        WG_ENGINE_API void destroy() noexcept;

        /** @brief Access a contract declared with ServiceRegistry::require in constant time. Anything else is fatal. */
        template<ServiceContract T>
        [[nodiscard]] T& get() const noexcept {
            return *static_cast<T*>(find_root(detail::SERVICE_KEY<T>.id));
        }

#if WG_ENABLE_NON_RETAIL
        /** @brief Constructed services in construction order. */
        [[nodiscard]] Span<const ServiceNode> get_graph() const noexcept { return m_nodes.as_span(); }
#endif

    private:
        friend class ServiceLifecycle;

        struct Instance {
            void*                    object  = nullptr; ///< Implementation, null for a borrowed instance.
            detail::Binding::Destroy destroy = nullptr;
            u32                      binding = 0; ///< Registry index, valid until the registry is released.
        };

        Status build(ServiceRegistry& registry) noexcept;
        WG_ENGINE_API void* find_root(StringId id) const noexcept;

    private:
        Allocator&               m_allocator;
        Array<Instance>          m_instances;
        HashMap<StringId, void*> m_roots; ///< Contracts by service identity.
        void*                    m_storage  = nullptr;
        const ServiceRegistry*   m_registry = nullptr; ///< Identity check only.
        bool                     m_running  = false;   ///< Set while a lifecycle has services to shut down.
#if WG_ENABLE_NON_RETAIL
        Array<ServiceNode> m_nodes;
        Array<u32>         m_edges;
#endif
    };

} // namespace wmoge::di
