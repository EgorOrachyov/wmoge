// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "service_graph_internal.hpp"

#include "diagnostics_internal.hpp"

#include <wmoge/core/try.hpp>

namespace wmoge::di::detail {

    namespace {

        constexpr StringView ARROW    = " -> ";
        constexpr StringView ELLIPSIS = "...";

        /** @brief Append whole names only, so that a long chain ends with an ellipsis. */
        template<usize N>
        bool append_name(FixedString<N>& text, StringView name) noexcept {
            const usize separator = text.empty() ? 0 : ARROW.size();
            if (separator + name.size() + ARROW.size() + ELLIPSIS.size() > N - text.size()) {
                if (!text.view().ends_with(ELLIPSIS)) {
                    text.append(text.empty() ? StringView{} : ARROW);
                    text.append(ELLIPSIS);
                }
                return false;
            }

            if (separator) {
                text.append(ARROW);
            }
            text.append(name);
            return true;
        }

        StringView describe(RegistrationErrorKind kind) noexcept {
            switch (kind) {
                case RegistrationErrorKind::DuplicateBinding:
                    return "duplicate binding";
                case RegistrationErrorKind::NameCollision:
                    return "service names share one identifier";
                case RegistrationErrorKind::MissingReplacementTarget:
                    return "replacement without an existing binding";
                case RegistrationErrorKind::RepeatedReplacement:
                    return "binding replaced twice";
                case RegistrationErrorKind::BindingCapacity:
                    return "binding capacity exceeded";
                case RegistrationErrorKind::DependencyCapacity:
                    return "dependency capacity exceeded";
                case RegistrationErrorKind::RootCapacity:
                    return "root capacity exceeded";
                case RegistrationErrorKind::ValueCapacity:
                    return "startup value capacity exceeded";
            }
            WG_UNREACHABLE();
        }

    } // namespace

    Status ServiceGraph::resolve() noexcept {
        report_registration_errors();
        if (m_registry.m_over_capacity) {
            // Dropped registrations would only produce misleading findings.
            return StatusCode::OutOfCapacity;
        }

        WG_TRY(reserve());
        report_incomplete_bindings();
        collect();
        order();
        return m_failed ? StatusCode::InvalidArgument : StatusCode::Ok;
    }

    Status ServiceGraph::reserve() noexcept {
        const usize bindings = m_registry.m_bindings.size();
        const usize edges    = m_registry.m_dependencies.size();
        WG_TRY(m_nodes.try_reserve(bindings, WG_ALLOC_META("service graph nodes")));
        WG_TRY(m_queue.try_reserve(bindings, WG_ALLOC_META("service graph queue")));
        WG_TRY(m_order.try_reserve(bindings, WG_ALLOC_META("service graph order")));
        WG_TRY(m_edges.try_reserve(edges, WG_ALLOC_META("service graph edges")));
        m_nodes.resize(bindings);
        for (usize i = 0; i < edges; ++i) {
            m_edges.push_back(NO_INDEX);
        }
        return StatusCode::Ok;
    }

    void ServiceGraph::report_registration_errors() noexcept {
        for (const auto& error : m_registry.m_errors) {
            m_failed = true;
            if (error.other.empty()) {
                WG_LOG_ERROR(
                    LOG_DI,
                    "Service registration failed: {}\n  {}, registered{}",
                    describe(error.kind),
                    error.name,
                    describe_origin(error.origin)
                );
            } else {
                WG_LOG_ERROR(
                    LOG_DI,
                    "Service registration failed: {}\n  {}, registered{}\n  {}, registered{}",
                    describe(error.kind),
                    error.name,
                    describe_origin(error.origin),
                    error.other,
                    describe_origin(error.other_origin)
                );
            }
        }

        if (m_registry.m_dropped_errors) {
            WG_LOG_ERROR(LOG_DI, "{} more service registration errors", m_registry.m_dropped_errors);
        }
    }

    void ServiceGraph::report_incomplete_bindings() noexcept {
        for (const auto& binding : m_registry.m_bindings) {
            if (!binding.construct && !binding.instance) {
                m_failed = true;
                WG_LOG_ERROR(
                    LOG_DI,
                    "Service registration failed: binding without a provider\n  {}, registered{}",
                    binding.key.name,
                    describe_origin(binding.origin)
                );
            }
        }
    }

    void ServiceGraph::collect() noexcept {
        for (const auto& root : m_registry.m_roots) {
            const u32 index = find_provider(root.key, root.origin);
            if (index != NO_INDEX) {
                visit(index, NO_INDEX);
            } else if (m_registry.find_binding(root.key.id) == NO_INDEX) {
                m_failed = true;
                WG_LOG_ERROR(
                    LOG_DI,
                    "Service resolution failed: missing root\n  {}, required{}",
                    root.key.name,
                    describe_origin(root.origin)
                );
            }
        }

        for (usize next = 0; next < m_queue.size(); ++next) {
            const u32   consumer = m_queue[next];
            const auto& binding  = m_registry.m_bindings[consumer];
            for (u32 i = 0; i < binding.dependency_count; ++i) {
                const u32   edge       = binding.first_dependency + i;
                const auto& dependency = m_registry.m_dependencies[edge];
                const u32   provider   = find_provider(dependency.key, binding.origin);
                m_edges[edge]          = provider;
                if (provider != NO_INDEX) {
                    visit(provider, consumer);
                } else if (!dependency.optional && m_registry.find_binding(dependency.key.id) == NO_INDEX) {
                    m_failed   = true;
                    auto chain = describe_chain(consumer);
                    append_name(chain, dependency.key.name);
                    WG_LOG_ERROR(
                        LOG_DI,
                        "Service resolution failed: missing binding\n  {}\n  {} required by {}, registered{}",
                        chain,
                        dependency.key.name,
                        binding.key.name,
                        describe_origin(binding.origin)
                    );
                }
            }
        }
    }

    void ServiceGraph::visit(u32 index, u32 parent) noexcept {
        auto& node = m_nodes[index];
        if (!node.reachable) {
            node.reachable = true;
            node.parent    = parent;
            m_queue.push_back(index);
        }
    }

    u32 ServiceGraph::find_provider(const ServiceKey& key, const ServiceOrigin& origin) noexcept {
        const u32 index = m_registry.find_binding(key.id);
        if (index == NO_INDEX) {
            return NO_INDEX;
        }

        const auto& binding = m_registry.m_bindings[index];
        if (binding.key.name == key.name) {
            return index;
        }

        m_failed = true;
        WG_LOG_ERROR(
            LOG_DI,
            "Service resolution failed: {}\n  {}, required{}\n  {}, registered{}",
            describe(RegistrationErrorKind::NameCollision),
            key.name,
            describe_origin(origin),
            binding.key.name,
            describe_origin(binding.origin)
        );
        return NO_INDEX;
    }

    void ServiceGraph::order() noexcept {
        usize remaining = m_queue.size();
        while (remaining) {
            u32 ready   = NO_INDEX;
            u32 blocked = NO_INDEX;
            for (u32 i = 0; i < m_nodes.size() && ready == NO_INDEX; ++i) {
                if (!m_nodes[i].reachable || m_nodes[i].placed) {
                    continue;
                }

                if (find_unplaced_provider(i) == NO_INDEX) {
                    ready = i;
                } else if (blocked == NO_INDEX) {
                    blocked = i;
                }
            }

            if (ready != NO_INDEX) {
                m_nodes[ready].placed = true;
                m_order.push_back(ready);
                --remaining;
                continue;
            }

            report_cycle(blocked);
            // Treat the reported cycle as resolved to find independent ones.
            for (u32 i = blocked; i != NO_INDEX; i = find_unplaced_provider(i)) {
                m_nodes[i].placed = true;
                --remaining;
            }
        }
    }

    u32 ServiceGraph::find_unplaced_provider(u32 index) const noexcept {
        for (const u32 provider : get_providers(m_registry.m_bindings[index])) {
            if (provider != NO_INDEX && !m_nodes[provider].placed) {
                return provider;
            }
        }
        return NO_INDEX;
    }

    void ServiceGraph::report_cycle(u32 start) noexcept {
        // Every blocked binding leads to another one, so this many steps end inside a cycle.
        for (usize i = 0; i < m_nodes.size(); ++i) {
            start = find_unplaced_provider(start);
        }

        ChainText chain;
        u32       current = start;
        do {
            append_name(chain, m_registry.m_bindings[current].key.name);
            current = find_unplaced_provider(current);
        } while (current != start);
        append_name(chain, m_registry.m_bindings[start].key.name);

        m_failed            = true;
        const auto& binding = m_registry.m_bindings[start];
        WG_LOG_ERROR(
            LOG_DI,
            "Service resolution failed: dependency cycle\n  {}\n  {} registered{}",
            chain,
            binding.key.name,
            describe_origin(binding.origin)
        );
    }

    ServiceGraph::ChainText ServiceGraph::describe_chain(u32 last) const noexcept {
        usize length = 0;
        for (u32 i = last; i != NO_INDEX; i = m_nodes[i].parent) {
            ++length;
        }

        ChainText chain;
        for (; length > 0; --length) {
            u32 current = last;
            for (usize i = 1; i < length; ++i) {
                current = m_nodes[current].parent;
            }

            if (!append_name(chain, m_registry.m_bindings[current].key.name)) {
                break;
            }
        }
        return chain;
    }

} // namespace wmoge::di::detail
