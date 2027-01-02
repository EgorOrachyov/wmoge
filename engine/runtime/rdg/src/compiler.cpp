// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "compiler_internal.hpp"

#include "resource_pool_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/validation.hpp>

#include <algorithm>
#include <memory>

namespace wmoge::rdg::detail {

    namespace {

        [[nodiscard]] bool covers(const CellState& lhs, const CellState& rhs) noexcept {
            return lhs.state.has_all(rhs.state) && lhs.stages.has_all(rhs.stages);
        }

        [[nodiscard]] bool is_read_state(const CellState& state) noexcept {
            return !state.state.empty() && rhi::READ_STATES.has_all(state.state);
        }

        void extend(Cell& cell, const CellState& state) noexcept {
            cell.current.state |= state.state;
            cell.current.stages |= state.stages;
            cell.open->after |= state.state;
            cell.open->after_stages |= state.stages;
        }

        [[nodiscard]] bool has_equal_states(const TransitionNode& lhs, const TransitionNode& rhs) noexcept {
            return lhs.resource == rhs.resource && lhs.before == rhs.before && lhs.after == rhs.after
                   && lhs.before_stages == rhs.before_stages && lhs.after_stages == rhs.after_stages
                   && lhs.discard == rhs.discard;
        }

        [[nodiscard]] bool append_mips(TransitionNode& target, const TransitionNode& source) noexcept {
            const bool fits = target.range.base_layer == source.range.base_layer
                              && target.range.layer_count == source.range.layer_count
                              && target.range.base_mip + target.range.mip_count == source.range.base_mip;
            target.range.mip_count += fits ? source.range.mip_count : 0;
            return fits;
        }

        [[nodiscard]] bool append_layers(TransitionNode& target, const TransitionNode& source) noexcept {
            const bool fits = target.range.base_mip == source.range.base_mip
                              && target.range.mip_count == source.range.mip_count
                              && target.range.base_layer + target.range.layer_count == source.range.base_layer;
            target.range.layer_count += fits ? source.range.layer_count : 0;
            return fits;
        }

        /** @brief Join neighboring cells that change in the same way. Returns the number of remaining transitions. */
        [[nodiscard]] usize
        merge(TransitionList& transitions, bool (*append)(TransitionNode&, const TransitionNode&) noexcept) noexcept {
            usize count      = 0;
            transitions.last = nullptr;
            for (TransitionNode* source = transitions.first; source != nullptr; source = source->next) {
                TransitionNode* target = transitions.last != nullptr ? transitions.first : source;
                while (target != source && !(has_equal_states(*target, *source) && append(*target, *source))) {
                    target = target == transitions.last ? source : target->next;
                }

                if (target == source) {
                    if (transitions.last != nullptr) {
                        transitions.last->next = source;
                    }

                    transitions.last = source;
                    ++count;
                }
            }

            if (transitions.last != nullptr) {
                transitions.last->next = nullptr;
            }

            return count;
        }

    } // namespace

    Compiler::Compiler(RenderGraph& graph) noexcept
        : m_graph(graph),
          m_pool(*graph.m_pool),
          m_scratch(graph.m_scratch) {}

    Status Compiler::run(u32 max_batch_count) noexcept {
        m_pool.begin_compile();
        remove_unused_passes();
        prepare_imports();
        for (PassNode* pass = m_graph.m_first_pass; pass != nullptr; pass = pass->next) {
            if (!pass->is_used) {
                continue;
            }

            WG_TRY(assign_resources(*pass));
            for (UseNode* use = pass->first_use; use != nullptr; use = use->next) {
                track(*pass, *use);
            }

            release_resources(*pass);
        }

        // Later reads can extend a transition of an earlier pass, so all barriers come last.
        track_final_states(m_graph.m_final_transitions);
        for (PassNode* pass = m_graph.m_first_pass; pass != nullptr; pass = pass->next) {
            pass->barriers = make_barriers(pass->transitions);
        }

        m_graph.m_final_barriers    = make_barriers(m_graph.m_final_transitions);
        m_graph.m_stats.pool_memory = m_pool.get_memory();
        split_batches(max_batch_count);
        return StatusCode::Ok;
    }

    void Compiler::remove_unused_passes() noexcept {
        for (PassNode* pass = m_graph.m_last_pass; pass != nullptr; pass = pass->previous) {
            pass->is_used = is_needed(*pass);
            if (pass->is_used) {
                use(*pass);
                ++m_graph.m_stats.pass_count;
            } else {
                ++m_graph.m_stats.removed_pass_count;
            }
        }
    }

    bool Compiler::is_needed(const PassNode& pass) const noexcept {
        if (pass.is_kept) {
            return true;
        }

        for (const UseNode* use = pass.first_use; use != nullptr; use = use->next) {
            if (use->is_read_only()) {
                continue;
            }

            if (use->resource->is_imported) {
                return true;
            }

            for (const UseNode* reader = use->resource->last_reader; reader != nullptr; reader = reader->next_reader) {
                if (overlaps(use->range, reader->range)) {
                    return true;
                }
            }
        }

        return false;
    }

    void Compiler::use(PassNode& pass) noexcept {
        for (UseNode* use = pass.first_use; use != nullptr; use = use->next) {
            ResourceNode& resource = *use->resource;
            resource.first_pass    = &pass;
            resource.last_pass     = resource.last_pass != nullptr ? resource.last_pass : &pass;
            resource.buffer_desc.usage |= rhi::get_required_buffer_usage(use->state);
            if (use->can_read()) {
                use->next_reader     = resource.last_reader;
                resource.last_reader = use;
            }

            if (resource.is_texture) {
                resource.has_parts = resource.has_parts || !is_whole(use->range, resource.texture_desc);
                if (!resource.is_imported) {
                    resource.texture_desc.usage |= rhi::get_required_texture_usage(use->state);
                }
            }
        }
    }

    void Compiler::prepare_imports() noexcept {
        for (ResourceNode* resource = m_graph.m_first_resource; resource != nullptr; resource = resource->next) {
            if (!resource->is_imported) {
                continue;
            }

            if (resource->has_parts) {
                resource->cell_mips   = resource->texture_desc.mip_count;
                resource->cell_layers = resource->texture_desc.layer_count;
            }

            const Span<Cell> cells = allocate<Cell>(static_cast<usize>(resource->cell_mips) * resource->cell_layers);
            for (Cell& cell : cells) {
                cell.current       = {.state = resource->import.before, .stages = resource->import.before_stages};
                cell.has_contents  = !resource->import.discard && !resource->import.before.empty();
                cell.needs_discard = resource->import.discard;
            }

            resource->cells = cells.data();
        }
    }

    Status Compiler::assign_resources(PassNode& pass) noexcept {
        for (UseNode* use = pass.first_use; use != nullptr; use = use->next) {
            ResourceNode& resource = *use->resource;
            if (resource.cells == nullptr) {
                WG_TRY(m_pool.acquire(resource, m_scratch));
                m_graph.m_stats.texture_count += resource.is_texture ? 1 : 0;
                m_graph.m_stats.reused_texture_count += resource.is_reused ? 1 : 0;
            }

            const Flags<rhi::ResourceState> shader_states =
                rhi::ResourceState::ShaderRead | rhi::ResourceState::ShaderWrite;
            if (resource.is_texture && !resource.is_imported && use->state.has_any(shader_states)
                && !is_whole(use->range, resource.texture_desc)) {
                const Result<rhi::TextureViewHandle> view = m_pool.get_view(resource, use->range);
                WG_TRY(view.status());
                use->view = view.value();
            }
        }

        if (pass.targets != nullptr) {
            resolve_targets(*pass.targets);
        }

        return StatusCode::Ok;
    }

    void Compiler::release_resources(const PassNode& pass) noexcept {
        for (const UseNode* use = pass.first_use; use != nullptr; use = use->next) {
            if (!use->resource->is_imported && use->resource->last_pass == &pass) {
                m_pool.release(*use->resource);
            }
        }
    }

    void Compiler::resolve_targets(TargetsNode& targets) noexcept {
        const rhi::Device& device = m_graph.m_device;
        for (u32 i = 0; i < targets.color_count; ++i) {
            targets.colors[i].view = device.get_default_view(targets.color_resources[i]->texture);
        }

        if (targets.depth_resource != nullptr) {
            targets.depth.view = device.get_default_view(targets.depth_resource->texture);
        }
    }

    void Compiler::track(PassNode& pass, const UseNode& use) noexcept {
        ResourceNode&   resource = *use.resource;
        const CellState state{.state = use.state, .stages = use.stages};
        const bool      has_single_cell = resource.cell_mips * resource.cell_layers == 1;
        const u32       mip_count       = has_single_cell ? 1 : use.range.mip_count;
        const u32       layer_count     = has_single_cell ? 1 : use.range.layer_count;
        for (u32 layer = use.range.base_layer; layer < use.range.base_layer + layer_count; ++layer) {
            for (u32 mip = use.range.base_mip; mip < use.range.base_mip + mip_count; ++mip) {
                const u32 index = layer * resource.cell_mips + mip;
                Cell&     cell  = resource.cells[index];
                WG_RDG_CHECK(
                    cell.has_contents || !use.needs_contents,
                    "Pass '{}' reads '{}', which no earlier pass has written",
                    pass.name.view(),
                    resource.name.view()
                );
                cell.has_contents = cell.has_contents || !use.is_read_only();
                if (use.is_read_only() && is_read_state(cell.current)) {
                    if (covers(cell.current, state)) {
                        continue;
                    }

                    if (cell.open != nullptr) {
                        extend(cell, state);
                        continue;
                    }
                }

                add_transition(pass.transitions, resource, index, state);
            }
        }
    }

    void Compiler::track_final_states(TransitionList& transitions) noexcept {
        for (ResourceNode* resource = m_graph.m_first_resource; resource != nullptr; resource = resource->next) {
            if (!resource->is_imported) {
                continue;
            }

            const CellState after{.state = resource->import.after, .stages = resource->import.after_stages};
            for (u32 index = 0; index < resource->cell_mips * resource->cell_layers; ++index) {
                Cell& cell = resource->cells[index];
                if (covers(cell.current, after) && covers(after, cell.current)) {
                    continue;
                }

                // The owner has to wait for every reader, so `after` must name all of them.
                if (cell.open != nullptr && is_read_state(after) && covers(after, cell.current)) {
                    extend(cell, after);
                } else {
                    add_transition(transitions, *resource, index, after);
                }
            }
        }
    }

    void Compiler::add_transition(
        TransitionList&  transitions,
        ResourceNode&    resource,
        u32              cell_index,
        const CellState& after
    ) noexcept {
        Cell&           cell   = resource.cells[cell_index];
        const CellState before = cell.current;
        const bool      drops  = cell.needs_discard && !before.state.empty();
        cell.current           = after;
        cell.needs_discard     = false;
        cell.open              = nullptr;
        if (!resource.is_texture && before.state.empty()) {
            return; // A new buffer has no layout and no earlier access.
        }

        TransitionNode& transition = allocate<TransitionNode>(1)[0];
        transition                 = {
            .resource = &resource,
            .range =
                {
                    .base_mip    = cell_index % resource.cell_mips,
                    .mip_count   = 1,
                    .base_layer  = cell_index / resource.cell_mips,
                    .layer_count = 1,
                },
            .before        = before.state,
            .after         = after.state,
            .before_stages = before.stages,
            .after_stages  = after.stages,
            .discard       = drops,
        };
        (transitions.last != nullptr ? transitions.last->next : transitions.first) = &transition;
        transitions.last                                                           = &transition;
        cell.open = is_read_state(after) ? &transition : nullptr;
    }

    Span<const rhi::Barrier> Compiler::make_barriers(TransitionList& transitions) noexcept {
        static_cast<void>(merge(transitions, append_mips));
        const usize count = merge(transitions, append_layers);
        if (count == 0) {
            return {};
        }

        m_graph.m_stats.barrier_count += static_cast<u32>(count);
        const Span<rhi::Barrier> barriers = allocate<rhi::Barrier>(count);
        const TransitionNode*    node     = transitions.first;
        for (rhi::Barrier& barrier : barriers) {
            const ResourceNode& resource = *node->resource;
            const bool          is_split = resource.is_texture && resource.cell_mips * resource.cell_layers > 1;
            barrier                      = {
                .texture       = resource.texture,
                .texture_range = is_split ? node->range : rhi::TextureRange{},
                .buffer        = resource.buffer,
                .before        = node->before,
                .after         = node->after,
                .before_stages = node->before_stages,
                .after_stages  = node->after_stages,
                .discard       = node->discard,
            };
            node = node->next;
        }

        return barriers;
    }

    void Compiler::split_batches(u32 max_batch_count) noexcept {
        const u32 pass_count  = m_graph.m_stats.pass_count;
        const u32 has_work    = pass_count != 0 || !m_graph.m_final_barriers.empty() ? 1 : 0;
        m_graph.m_batch_count = std::max(std::min(max_batch_count, pass_count), has_work);

        m_graph.m_stats.batch_count   = m_graph.m_batch_count;
        const Span<BatchNode> batches = allocate<BatchNode>(m_graph.m_batch_count);
        const PassNode*       pass    = m_graph.m_first_pass;
        u32                   first   = 0;
        for (u32 i = 0; i < batches.size(); ++i) {
            const u32 end         = static_cast<u32>(static_cast<u64>(pass_count) * (i + 1) / m_graph.m_batch_count);
            batches[i].pass_count = end - first;
            for (; first < end; pass = pass->next) {
                if (pass->is_used) {
                    batches[i].first_pass = batches[i].first_pass != nullptr ? batches[i].first_pass : pass;
                    ++first;
                }
            }
        }

        m_graph.m_batches         = batches;
        m_graph.m_command_buffers = allocate<rhi::CommandBuffer*>(batches.size());
    }

    template<typename T>
    Span<T> Compiler::allocate(usize count) noexcept {
        if (count == 0) {
            return {};
        }

        auto* const storage = static_cast<T*>(m_scratch.allocate(count * sizeof(T), alignof(T)));
        std::uninitialized_value_construct_n(storage, count);
        return {storage, count};
    }

} // namespace wmoge::rdg::detail
