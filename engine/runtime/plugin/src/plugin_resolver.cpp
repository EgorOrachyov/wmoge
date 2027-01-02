// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "plugin_resolver_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/core/try.hpp>

#include <algorithm>

namespace wmoge::plugin {

    namespace {

        constexpr usize MAX_NAME_SIZE = 63;

        /** @brief The name is part of a C identifier and of file names. */
        [[nodiscard]] bool is_valid_name(StringView name) noexcept {
            const auto is_letter = [](char c) { return c >= 'a' && c <= 'z'; };
            return !name.empty() && name.size() <= MAX_NAME_SIZE && is_letter(name.front())
                   && std::ranges::all_of(name, [&](char c) {
                          return is_letter(c) || (c >= '0' && c <= '9') || c == '_';
                      });
        }

    } // namespace

    Status PluginResolver::resolve() noexcept {
        const usize count = m_desc.available.size();
        WG_TRY(m_nodes.try_reserve(count, WG_ALLOC_META("plugin nodes")));
        WG_TRY(m_order.try_reserve(count, WG_ALLOC_META("plugin order")));
        for (usize i = 0; i < count; ++i) {
            m_nodes.push_back({});
        }

        check_names();
        for (const StringView name : m_desc.selected) {
            visit(name, NONE);
        }

        return m_status;
    }

    void PluginResolver::check_names() noexcept {
        const Span<const AvailablePlugin> available = m_desc.available;
        for (usize i = 0; i < available.size(); ++i) {
            const StringView name = available[i].name;
            if (!is_valid_name(name)) {
                WG_LOG_ERROR(LOG_PLUGIN, "Plugin '{}' has an invalid name", name);
                fail(StatusCode::InvalidArgument);
            } else if (const u32 first = find(name); first != i) {
                WG_LOG_ERROR(
                    LOG_PLUGIN,
                    "Plugin '{}' exists twice, in '{}' and '{}'",
                    name,
                    available[first].path,
                    available[i].path
                );
                fail(StatusCode::InvalidArgument);
            }
        }

        const Span<const StringView> selected = m_desc.selected;
        for (usize i = 0; i < selected.size(); ++i) {
            const auto end = selected.begin() + static_cast<isize>(i);
            if (std::find(selected.begin(), end, selected[i]) != end) {
                WG_LOG_ERROR(LOG_PLUGIN, "Plugin '{}' is selected twice", selected[i]);
                fail(StatusCode::InvalidArgument);
            }
        }
    }

    void PluginResolver::visit(StringView name, u32 dependent) noexcept {
        const u32 index = find(name);
        if (index == NONE) {
            WG_LOG_ERROR(LOG_PLUGIN, "Unknown plugin '{}', {}", name, describe_chain(dependent, NONE));
            fail(StatusCode::NotFound);
            return;
        }

        Node& node = m_nodes[index];
        if (node.state == State::Visiting) {
            WG_LOG_ERROR(LOG_PLUGIN, "Plugin '{}' depends on itself, {}", name, describe_chain(dependent, index));
            fail(StatusCode::InvalidArgument);
            return;
        }

        if (node.state == State::Done) {
            return;
        }

        node = {State::Visiting, dependent};
        for (const StringView dependency : m_desc.available[index].dependencies) {
            visit(dependency, index);
        }

        node.state = State::Done;
        m_order.push_back(index);
    }

    void PluginResolver::fail(StatusCode code) noexcept {
        if (m_status.is_ok()) {
            m_status = code;
        }
    }

    u32 PluginResolver::find(StringView name) const noexcept {
        for (usize i = 0; i < m_desc.available.size(); ++i) {
            if (m_desc.available[i].name == name) {
                return static_cast<u32>(i);
            }
        }

        return NONE;
    }

    PluginResolver::Reason PluginResolver::describe_chain(u32 dependent, u32 last) const noexcept {
        if (dependent == NONE) {
            return Reason("selected by the application");
        }

        Reason reason;
        for (u32 i = dependent; i != NONE; i = i == last ? NONE : m_nodes[i].dependent) {
            const StringView name      = m_desc.available[i].name;
            const StringView separator = reason.empty() ? "needed by " : ", needed by ";
            if (reason.size() + separator.size() + name.size() > Reason::capacity() - 4) {
                reason.append(" ...");
                break;
            }

            reason.append(separator);
            reason.append(name);
        }

        return reason;
    }

} // namespace wmoge::plugin
