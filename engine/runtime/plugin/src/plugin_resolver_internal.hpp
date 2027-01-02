// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/plugin/plugin_manager.hpp>

namespace wmoge::plugin {

    /** @brief Orders the selected plugins so that dependencies come first. Ties keep the order of selection. */
    class PluginResolver {
    public:
        using Reason = FixedString<256>;

        PluginResolver(Allocator& allocator, const PluginLoadDesc& desc) noexcept
            : m_desc(desc),
              m_nodes(allocator),
              m_order(allocator) {}

        /** @brief Report all independent problems and return the first. */
        [[nodiscard]] Status resolve() noexcept;

        /** @brief Return indices of the available plugins. */
        [[nodiscard]] Span<const u32> order() const noexcept { return m_order.as_span(); }

        /** @brief Describe the chain of dependents that selected a plugin, such as "needed by b, needed by a". */
        [[nodiscard]] Reason describe(u32 index) const noexcept {
            return describe_chain(m_nodes[index].dependent, NONE);
        }

    private:
        static constexpr u32 NONE = ~u32{0};

        enum class State : u8 {
            Unvisited,
            Visiting,
            Done,
        };

        struct Node {
            State state     = State::Unvisited;
            u32   dependent = NONE; ///< Plugin that needed this one first.
        };

        void check_names() noexcept;
        void visit(StringView name, u32 dependent) noexcept;
        void fail(StatusCode code) noexcept;
        [[nodiscard]] u32 find(StringView name) const noexcept;

        /** @brief Follow the dependents up to the selection or the given plugin. */
        [[nodiscard]] Reason describe_chain(u32 dependent, u32 last) const noexcept;

    private:
        const PluginLoadDesc& m_desc;
        Array<Node>           m_nodes; ///< Parallel to the available plugins.
        Array<u32>            m_order;
        Status                m_status;
    };

} // namespace wmoge::plugin
