// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/di/service_registry.hpp>

namespace wmoge::di::detail {

    /** @brief Resolves registrations into a deterministic construction order and reports every finding. */
    class ServiceGraph {
    public:
        ServiceGraph(const ServiceRegistry& registry, Allocator& allocator) noexcept
            : m_registry(registry),
              m_nodes(allocator),
              m_queue(allocator),
              m_order(allocator),
              m_edges(allocator) {}

        [[nodiscard]] Status resolve() noexcept;

        /** @brief Binding indices, dependencies before consumers. */
        [[nodiscard]] Span<const u32> get_order() const noexcept { return m_order.as_span(); }

        /** @brief Provider indices of one binding in declaration order. Absent optional services are NO_INDEX. */
        [[nodiscard]] Span<const u32> get_providers(const Binding& binding) const noexcept {
            return m_edges.as_span().subspan(binding.first_dependency, binding.dependency_count);
        }

    private:
        struct Node {
            u32  parent    = NO_INDEX; ///< Consumer that first reached this binding, none for a root.
            bool reachable = false;
            bool placed    = false;
        };

        using ChainText = FixedString<256>;

        Status reserve() noexcept;
        void report_registration_errors() noexcept;
        void report_incomplete_bindings() noexcept;
        void collect() noexcept;
        void visit(u32 index, u32 parent) noexcept;
        u32 find_provider(const ServiceKey& key, const ServiceOrigin& origin) noexcept;
        void order() noexcept;
        u32 find_unplaced_provider(u32 index) const noexcept;
        void report_cycle(u32 start) noexcept;
        ChainText describe_chain(u32 last) const noexcept;

    private:
        const ServiceRegistry& m_registry;
        Array<Node>            m_nodes; ///< Parallel to the registry bindings.
        Array<u32>             m_queue;
        Array<u32>             m_order;
        Array<u32>             m_edges; ///< Parallel to the registry dependencies.
        bool                   m_failed = false;
    };

} // namespace wmoge::di::detail
