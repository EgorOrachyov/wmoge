// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/di/service_container.hpp>

#include "diagnostics_internal.hpp"
#include "service_graph_internal.hpp"

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/numeric.hpp>
#include <wmoge/core/try.hpp>

namespace wmoge::di {

    using detail::NO_INDEX;

    Status ServiceContainer::construct(ServiceRegistry& registry) noexcept {
        WG_VERIFY(!m_registry, "Service container is already constructed");
        registry.verify_open();

        const Status status = build(registry);
        if (!status) {
            destroy();
            WG_LOG_ERROR(LOG_DI, "Service construction failed: {}", status);
            return status;
        }

        registry.seal();
        m_registry = &registry;
        return StatusCode::Ok;
    }

    Status ServiceContainer::build(ServiceRegistry& registry) noexcept {
        detail::ServiceGraph graph(registry, m_allocator);
        WG_TRY(graph.resolve());

        const auto order            = graph.get_order();
        usize      total_size       = 0;
        usize      total_alignment  = 1;
        usize      max_dependencies = 0;
        for (const u32 index : order) {
            const auto& binding = registry.m_bindings[index];
            if (binding.dependency_count > max_dependencies) {
                max_dependencies = binding.dependency_count;
            }

            if (binding.instance) {
                continue;
            }

            usize offset = 0;
            if (!try_align_up(total_size, binding.alignment, offset) || !try_add(offset, binding.size, total_size)) {
                return StatusCode::Overflow;
            }

            if (binding.alignment > total_alignment) {
                total_alignment = binding.alignment;
            }
        }

        const auto   meta = WG_ALLOC_META("service graph");
        Array<void*> contracts(m_allocator); // Parallel to the registry bindings.
        Array<void*> arguments(m_allocator);
        WG_TRY(contracts.try_reserve(registry.m_bindings.size(), meta));
        WG_TRY(arguments.try_reserve(max_dependencies, meta));
        WG_TRY(m_instances.try_reserve(order.size(), WG_ALLOC_META("service instances")));
        WG_TRY(m_roots.try_reserve(registry.m_roots.size(), WG_ALLOC_META("service roots")));
#if WG_ENABLE_NON_RETAIL
        WG_TRY(m_nodes.try_reserve(order.size(), WG_ALLOC_META("service inspection nodes")));
        WG_TRY(m_edges.try_reserve(registry.m_dependencies.size(), WG_ALLOC_META("service inspection edges")));
        Array<u32> positions(m_allocator); // Parallel to the registry bindings.
        WG_TRY(positions.try_reserve(registry.m_bindings.size(), meta));
        positions.resize(registry.m_bindings.size());
#endif
        if (total_size) {
            m_storage = m_allocator.try_allocate(total_size, total_alignment, WG_ALLOC_META("services"));
            if (!m_storage) {
                return StatusCode::OutOfMemory;
            }
        }

        contracts.resize(registry.m_bindings.size());
        usize used = 0;
        for (const u32 index : order) {
            const auto& binding   = registry.m_bindings[index];
            const auto  providers = graph.get_providers(binding);
            if (binding.instance) {
                contracts[index] = binding.instance;
                m_instances.push_back({nullptr, nullptr, index});
            } else {
                arguments.clear();
                for (const u32 provider : providers) {
                    arguments.push_back(provider == NO_INDEX ? nullptr : contracts[provider]);
                }

                const bool aligned = try_align_up(used, binding.alignment, used);
                WG_ASSERT(aligned);
                static_cast<void>(aligned);
                void* object = static_cast<byte*>(m_storage) + used;
                used += binding.size;
                binding.construct(object, arguments.data(), binding.values);
                contracts[index] = binding.to_contract(object);
                m_instances.push_back({object, binding.destroy, index});
            }

#if WG_ENABLE_NON_RETAIL
            const usize first = m_edges.size();
            positions[index]  = static_cast<u32>(m_nodes.size());
            for (const u32 provider : providers) {
                if (provider != NO_INDEX) {
                    m_edges.push_back(positions[provider]);
                }
            }
            m_nodes.push_back({
                .name         = binding.key.name,
                .origin       = binding.origin,
                .dependencies = m_edges.as_span().subspan(first),
                .external     = binding.instance != nullptr,
            });
#endif
        }

        for (const auto& root : registry.m_roots) {
            m_roots.push_back({root.key.id, contracts[registry.find_binding(root.key.id)]});
        }

        return StatusCode::Ok;
    }

    void ServiceContainer::destroy() noexcept {
        WG_VERIFY(!m_running, "Shut down the service lifecycle before destroying services");
        while (!m_instances.empty()) {
            const Instance instance = m_instances.back();
            m_instances.pop_back();
            if (instance.destroy) {
                instance.destroy(instance.object);
            }
        }

        m_instances.release();
        m_roots.release();
#if WG_ENABLE_NON_RETAIL
        m_nodes.release();
        m_edges.release();
#endif
        m_allocator.deallocate(m_storage);
        m_storage  = nullptr;
        m_registry = nullptr;
    }

    void* ServiceContainer::find_root(StringId id) const noexcept {
        for (const auto& root : m_roots) {
            if (root.id == id) {
                return root.contract;
            }
        }
        WG_PANIC("Only services declared with ServiceRegistry::require are accessible");
    }

} // namespace wmoge::di
