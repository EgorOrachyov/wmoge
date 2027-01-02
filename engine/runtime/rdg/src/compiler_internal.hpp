// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "graph_internal.hpp"

#include <wmoge/core/memory/linear_allocator.hpp>
#include <wmoge/core/status.hpp>

namespace wmoge::rdg::detail {

    class ResourcePool;

    /** @brief Turns the passes of one graph into barriers, resources and batches. Allocates only scratch memory. */
    class Compiler {
    public:
        explicit Compiler(RenderGraph& graph) noexcept;

        Status run(u32 max_batch_count) noexcept;

    private:
        void remove_unused_passes() noexcept;
        [[nodiscard]] bool is_needed(const PassNode& pass) const noexcept;
        void use(PassNode& pass) noexcept;

        void prepare_imports() noexcept;
        Status assign_resources(PassNode& pass) noexcept;
        void release_resources(const PassNode& pass) noexcept;
        void resolve_targets(TargetsNode& targets) noexcept;

        void track(PassNode& pass, const UseNode& use) noexcept;
        void track_final_states(TransitionList& transitions) noexcept;
        void add_transition(
            TransitionList&  transitions,
            ResourceNode&    resource,
            u32              cell_index,
            const CellState& after
        ) noexcept;

        [[nodiscard]] Span<const rhi::Barrier> make_barriers(TransitionList& transitions) noexcept;
        void split_batches(u32 max_batch_count) noexcept;

        template<typename T>
        [[nodiscard]] Span<T> allocate(usize count) noexcept;

    private:
        RenderGraph&     m_graph;
        ResourcePool&    m_pool;
        LinearAllocator& m_scratch;
    };

} // namespace wmoge::rdg::detail
