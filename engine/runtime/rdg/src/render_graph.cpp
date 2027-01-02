// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "compiler_internal.hpp"
#include "graph_internal.hpp"
#include "log_internal.hpp"
#include "resource_pool_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/rhi/validation.hpp>

#include <algorithm>
#include <atomic>
#include <memory>

namespace wmoge::rdg {

    namespace {

        using detail::GraphAccess;
        using detail::PassNode;
        using detail::ResourceNode;
        using detail::UseNode;

        /** @brief Distinguishes the frames of all graphs. */
        constinit std::atomic<u64> g_next_graph{1};

        /** @brief Readable list of states for logs and errors. */
        class StateText {
        public:
            explicit StateText(Flags<rhi::ResourceState> state) noexcept {
                constexpr StringView NAMES[] = {
                    "CopySource",
                    "CopyDestination",
                    "ShaderRead",
                    "ShaderWrite",
                    "RenderTarget",
                    "DepthWrite",
                    "DepthRead",
                    "IndexBuffer",
                    "IndirectArguments",
                    "Present",
                };
                for (usize i = 0; i < std::size(NAMES); ++i) {
                    if (state.has(static_cast<rhi::ResourceState>(1u << i))) {
                        append(NAMES[i]);
                    }
                }

                if (m_size == 0) {
                    append("Undefined");
                }
            }

            [[nodiscard]] StringView view() const noexcept { return {m_text, m_size}; }

        private:
            void append(StringView name) noexcept {
                if (m_size != 0) {
                    m_text[m_size++] = '|';
                }

                std::ranges::copy(name, m_text + m_size);
                m_size += name.size();
            }

            char  m_text[128]; ///< Fits all names together.
            usize m_size = 0;
        };

    } // namespace

    RenderGraph::RenderGraph(Allocator& allocator, rhi::Device& device) noexcept
        : m_allocator(allocator),
          m_device(device) {}

    RenderGraph::~RenderGraph() {
        shutdown();
    }

    Status RenderGraph::initialize(const RenderGraphDesc& desc) noexcept {
        WG_VERIFY(m_pool == nullptr, "The render graph is already initialized");
        if (desc.scratch_size == 0 || desc.max_unused_frames == 0) {
            return StatusCode::InvalidArgument;
        }

        void* const scratch = m_allocator.try_allocate(desc.scratch_size, WG_ALLOC_META("rdg_scratch"));
        if (scratch == nullptr) {
            return StatusCode::OutOfMemory;
        }

        m_storage = {static_cast<byte*>(scratch), desc.scratch_size};
        m_scratch.reset(m_storage);

        void* const pool = m_allocator.try_allocate(
            sizeof(detail::ResourcePool),
            alignof(detail::ResourcePool),
            WG_ALLOC_META("rdg_pool")
        );
        Status status = StatusCode::OutOfMemory;
        if (pool != nullptr) {
            m_pool = std::construct_at(static_cast<detail::ResourcePool*>(pool), m_allocator, m_device);
            status = m_pool->initialize(desc);
        }

        if (!status) {
            shutdown();
        }

        return status;
    }

    void RenderGraph::shutdown() noexcept {
        if (m_pool != nullptr) {
            std::destroy_at(m_pool);
            m_allocator.deallocate(m_pool);
            m_pool = nullptr;
        }

        m_scratch.reset(MemoryBlock{});
        m_allocator.deallocate(m_storage.data);
        m_storage     = {};
        m_state       = State::Idle;
        m_batch_count = 0;
    }

    void RenderGraph::begin() noexcept {
        WG_VERIFY(m_pool != nullptr, "Initialize the render graph first");
        WG_ASSERT(
            m_state != State::Compiled
                || std::ranges::none_of(m_command_buffers, [](const auto* recorded) { return recorded != nullptr; }),
            "Submit the recorded graph before starting another one"
        );
        m_scratch.reset();
        m_state             = State::Building;
        m_graph             = g_next_graph.fetch_add(1, std::memory_order_relaxed);
        m_first_pass        = nullptr;
        m_last_pass         = nullptr;
        m_first_resource    = nullptr;
        m_last_resource     = nullptr;
        m_batches           = {};
        m_command_buffers   = {};
        m_final_transitions = {};
        m_final_barriers    = {};
        m_batch_count       = 0;
        m_pass_count        = 0;
        m_stats             = {};
    }

    void RenderGraph::restore(u32 pass_count) noexcept {
        WG_VERIFY(m_state == State::Failed, "Only a graph that could not be compiled can be restored");
        WG_VERIFY(pass_count <= m_pass_count, "The graph has fewer passes");
        m_last_pass     = nullptr;
        m_pass_count    = pass_count;
        PassNode** link = &m_first_pass;
        for (; pass_count > 0; --pass_count) {
            m_last_pass = *link;
            link        = &m_last_pass->next;
        }

        *link = nullptr;

        // Forget all results of the failed compilation.
        for (PassNode* pass = m_first_pass; pass != nullptr; pass = pass->next) {
            pass->is_used     = false;
            pass->transitions = {};
            pass->barriers    = {};
            for (UseNode* use = pass->first_use; use != nullptr; use = use->next) {
                use->view        = {};
                use->next_reader = nullptr;
            }
        }

        for (ResourceNode* resource = m_first_resource; resource != nullptr; resource = resource->next) {
            resource->is_reused         = false;
            resource->has_parts         = false;
            resource->pool_index        = 0;
            resource->first_pass        = nullptr;
            resource->last_pass         = nullptr;
            resource->last_reader       = nullptr;
            resource->cells             = nullptr;
            resource->cell_mips         = 1;
            resource->cell_layers       = 1;
            resource->buffer_desc.usage = {};
            if (!resource->is_imported) {
                resource->texture            = {};
                resource->buffer             = {};
                resource->texture_desc.usage = {};
            }
        }

        m_final_transitions = {};
        m_stats             = {};
        m_state             = State::Building;
    }

    TextureRef RenderGraph::create_texture(GraphName name, const TextureDesc& desc) noexcept {
        ResourceNode& resource = add_resource(name);
        resource.is_texture    = true;
        resource.texture_desc  = {
            .name        = name.view(),
            .type        = desc.type,
            .format      = desc.format,
            .extent      = desc.extent,
            .mip_count   = desc.mip_count,
            .layer_count = desc.layer_count,
            .usage       = {},
        };
        return GraphAccess::make_ref<rhi::Texture>(resource, m_graph);
    }

    BufferRef RenderGraph::create_buffer(GraphName name, const BufferDesc& desc) noexcept {
        ResourceNode& resource = add_resource(name);
        resource.buffer_desc   = {.name = name.view(), .size = desc.size, .usage = {}};
        return GraphAccess::make_ref<rhi::Buffer>(resource, m_graph);
    }

    TextureRef
    RenderGraph::import_texture(GraphName name, rhi::TextureHandle texture, const ImportDesc& desc) noexcept {
        ResourceNode& resource = add_resource(name);
        resource.is_texture    = true;
        resource.is_imported   = true;
        resource.texture       = texture;
        resource.texture_desc  = m_device.get_desc(texture);
        resource.import        = desc;
        check_import(resource);
        return GraphAccess::make_ref<rhi::Texture>(resource, m_graph);
    }

    BufferRef RenderGraph::import_buffer(GraphName name, rhi::BufferHandle buffer, const ImportDesc& desc) noexcept {
        ResourceNode& resource = add_resource(name);
        resource.is_imported   = true;
        resource.buffer        = buffer;
        resource.import        = desc;
        check_import(resource);
        return GraphAccess::make_ref<rhi::Buffer>(resource, m_graph);
    }

    ResourceNode& RenderGraph::add_resource(GraphName name) noexcept {
        WG_VERIFY(m_state == State::Building, "Add resources between begin and compile");
        auto* const resource = std::construct_at(
            static_cast<ResourceNode*>(m_scratch.allocate(sizeof(ResourceNode), alignof(ResourceNode)))
        );
        resource->name                                                          = name;
        (m_last_resource != nullptr ? m_last_resource->next : m_first_resource) = resource;
        m_last_resource                                                         = resource;
        return *resource;
    }

    void RenderGraph::check_import([[maybe_unused]] const ResourceNode& resource) const noexcept {
#if WG_ENABLE_ASSERTS
        for (const ResourceNode* other = m_first_resource; other != &resource; other = other->next) {
            WG_RDG_CHECK(
                !other->is_imported || other->texture != resource.texture || other->buffer != resource.buffer,
                "'{}' is already imported as '{}'",
                resource.name.view(),
                other->name.view()
            );
        }

        const ImportDesc& desc = resource.import;
        WG_RDG_CHECK(
            rhi::validate(
                rhi::Barrier{
                    .texture       = resource.texture,
                    .buffer        = resource.buffer,
                    .before        = desc.before,
                    .after         = desc.after,
                    .before_stages = desc.before_stages,
                    .after_stages  = desc.after_stages,
                }
            ),
            "'{}' is imported with invalid states or without their stages",
            resource.name.view()
        );

        const detail::CellState* const known = m_pool->find_known_state(resource);
        if (known == nullptr || (known->state == desc.before && known->stages == desc.before_stages)) {
            return;
        }

        // The swapchain returns its presented images without contents.
        const bool is_acquired_image = known->state == rhi::ResourceState::Present && desc.before.empty();
        WG_RDG_CHECK(
            is_acquired_image,
            "'{}' is imported in state {} with stages {:#x}, but the last graph left it in {} with stages {:#x}",
            resource.name.view(),
            StateText(desc.before).view(),
            desc.before_stages.bits(),
            StateText(known->state).view(),
            known->stages.bits()
        );
#endif
    }

    PassNode& RenderGraph::begin_pass(GraphName name, const void* function, detail::RecordFunction record) noexcept {
        WG_VERIFY(m_state == State::Building, "Add passes between begin and compile");
        auto* const pass =
            std::construct_at(static_cast<PassNode*>(m_scratch.allocate(sizeof(PassNode), alignof(PassNode))));
        pass->name                                                  = name;
        pass->function                                              = function;
        pass->record                                                = record;
        pass->previous                                              = m_last_pass;
        (m_last_pass != nullptr ? m_last_pass->next : m_first_pass) = pass;
        m_last_pass                                                 = pass;
        ++m_pass_count;
        return *pass;
    }

    void RenderGraph::end_pass([[maybe_unused]] PassNode& pass) noexcept {
#if WG_ENABLE_ASSERTS
        for (u32 slot = 0; pass.targets != nullptr && slot < pass.targets->color_count; ++slot) {
            WG_RDG_CHECK(
                pass.targets->color_resources[slot] != nullptr,
                "Pass '{}' leaves out render target {}",
                pass.name.view(),
                slot
            );
        }
#endif
    }

    template<typename Tag>
    ResourceNode&
    RenderGraph::resolve([[maybe_unused]] const PassNode& pass, ResourceRef<Tag> resource) const noexcept {
        WG_RDG_CHECK(resource, "Pass '{}' declares a null reference", pass.name.view());
        WG_RDG_CHECK(
            GraphAccess::get_graph(resource) == m_graph,
            "Pass '{}' declares a reference from another graph",
            pass.name.view()
        );
        return *GraphAccess::get_node(resource);
    }

    template ResourceNode& RenderGraph::resolve(const PassNode&, TextureRef) const noexcept;
    template ResourceNode& RenderGraph::resolve(const PassNode&, BufferRef) const noexcept;

    detail::TargetsNode& RenderGraph::get_targets(PassNode& pass) noexcept {
        if (pass.targets == nullptr) {
            pass.targets = std::construct_at(
                static_cast<detail::TargetsNode*>(
                    m_scratch.allocate(sizeof(detail::TargetsNode), alignof(detail::TargetsNode))
                )
            );
        }

        return *pass.targets;
    }

    void RenderGraph::add_use(PassNode& pass, const UseNode& use) noexcept {
        const ResourceNode& resource = *use.resource;
        rhi::TextureRange   range{.mip_count = 1, .layer_count = 1};
        if (resource.is_texture) {
            WG_RDG_CHECK(
                rhi::is_valid_range(use.range, resource.texture_desc),
                "Pass '{}' declares a range beyond '{}'",
                pass.name.view(),
                resource.name.view()
            );
            range = rhi::resolve(use.range, resource.texture_desc);
        }

#if WG_ENABLE_ASSERTS
        const Flags<rhi::ResourceState> shader_states =
            rhi::ResourceState::ShaderRead | rhi::ResourceState::ShaderWrite;
        WG_RDG_CHECK(
            !use.state.has_any(shader_states) || !use.stages.empty(),
            "Pass '{}' declares '{}' without shader stages",
            pass.name.view(),
            resource.name.view()
        );
        for (const UseNode* other = pass.first_use; other != nullptr; other = other->next) {
            WG_RDG_CHECK(
                other->resource != &resource || !detail::overlaps(other->range, range)
                    || (other->is_read_only() && use.is_read_only()),
                "Pass '{}' declares conflicting uses of '{}': {} and {}",
                pass.name.view(),
                resource.name.view(),
                StateText(other->state).view(),
                StateText(use.state).view()
            );
        }
#endif

        auto* const node =
            std::construct_at(static_cast<UseNode*>(m_scratch.allocate(sizeof(UseNode), alignof(UseNode))), use);
        node->range                                                       = range;
        (pass.last_use != nullptr ? pass.last_use->next : pass.first_use) = node;
        pass.last_use                                                     = node;
    }

    Status RenderGraph::compile(const CompileDesc& desc) noexcept {
        WG_PROFILE_SCOPE("compile render graph");
        WG_VERIFY(m_state == State::Building, "Begin a graph before compiling it");
        WG_VERIFY(desc.max_batch_count != 0, "A graph needs at least one batch");
        const Status status = detail::Compiler(*this).run(desc.max_batch_count);
        if (!status) {
            m_state = State::Failed;
            return status;
        }

        m_state = State::Compiled;
        WG_PROFILE_VALUE("rdg passes", m_stats.pass_count);
        WG_PROFILE_VALUE("rdg barriers", m_stats.barrier_count);
        WG_PROFILE_VALUE("rdg reused textures", m_stats.reused_texture_count);
        WG_PROFILE_VALUE("rdg pool memory", m_stats.pool_memory);
        return StatusCode::Ok;
    }

    void RenderGraph::record(u32 batch, u32 recording_slot) noexcept {
        WG_PROFILE_SCOPE("record render graph");
        WG_VERIFY(m_state == State::Compiled, "Compile the graph before recording it");
        WG_VERIFY(batch < m_batch_count, "The graph has fewer batches");
        WG_VERIFY(m_command_buffers[batch] == nullptr, "The batch is already recorded");
        rhi::CommandBuffer& command_buffer = m_device.acquire_command_buffer(rhi::QueueType::Graphics, recording_slot);
        const PassNode*     pass           = m_batches[batch].first_pass;
        for (u32 count = m_batches[batch].pass_count; count != 0; pass = pass->next) {
            if (pass->is_used) {
                record_pass(*pass, command_buffer);
                --count;
            }
        }

        if (batch == m_batch_count - 1 && !m_final_barriers.empty()) {
            command_buffer.barrier(m_final_barriers);
        }

        command_buffer.close();
        m_command_buffers[batch] = &command_buffer;
    }

    void RenderGraph::record_all(u32 recording_slot) noexcept {
        for (u32 batch = 0; batch < m_batch_count; ++batch) {
            record(batch, recording_slot);
        }
    }

    void RenderGraph::record_pass(const PassNode& pass, rhi::CommandBuffer& command_buffer) const noexcept {
        WG_RHI_REGION(command_buffer, pass.name.view());
        if (!pass.barriers.empty()) {
            command_buffer.barrier(pass.barriers);
        }

        if (pass.targets != nullptr) {
            const detail::TargetsNode& targets = *pass.targets;
            const ResourceNode&        target =
                targets.color_count != 0 ? *targets.color_resources[0] : *targets.depth_resource;
            const rhi::Extent3D extent = target.texture_desc.extent;
            command_buffer.begin_rendering(
                {.colors = Span<const rhi::ColorAttachment>(targets.colors).first(targets.color_count),
                 .depth  = targets.depth}
            );
            command_buffer.set_viewport(
                {.width = static_cast<f32>(extent.width), .height = static_cast<f32>(extent.height)}
            );
            command_buffer.set_scissor({.width = extent.width, .height = extent.height});
        }

        PassContext context(m_device, pass, command_buffer, m_graph);
        pass.record(pass.function, context);
        if (pass.targets != nullptr) {
            command_buffer.end_rendering();
        }
    }

    Result<rhi::SubmitPoint> RenderGraph::submit(const SubmitDesc& desc) noexcept {
        WG_VERIFY(m_state == State::Compiled, "Compile and record the graph before submitting it");
        WG_VERIFY(
            std::ranges::all_of(m_command_buffers, [](const auto* recorded) { return recorded != nullptr; }),
            "Record every batch before submitting the graph"
        );
        const Result<rhi::SubmitPoint> point = m_device.submit({
            .queue           = rhi::QueueType::Graphics,
            .command_buffers = m_command_buffers,
            .wait_points     = desc.wait_points,
            .swapchains      = desc.swapchains,
        });
        m_state                              = State::Idle;
        if (point) {
            m_pool->end_frame(m_first_resource);
        }

        return point;
    }

    void RenderGraph::set_known_state(
        rhi::TextureHandle        texture,
        Flags<rhi::ResourceState> state,
        Flags<rhi::ShaderStage>   stages
    ) noexcept {
        WG_VERIFY(m_pool != nullptr, "Initialize the render graph first");
        m_pool->set_known_state(texture, {.state = state, .stages = stages});
    }

    void RenderGraph::set_known_state(
        rhi::BufferHandle         buffer,
        Flags<rhi::ResourceState> state,
        Flags<rhi::ShaderStage>   stages
    ) noexcept {
        WG_VERIFY(m_pool != nullptr, "Initialize the render graph first");
        m_pool->set_known_state(buffer, {.state = state, .stages = stages});
    }

    void RenderGraph::log_graph() const noexcept {
        WG_VERIFY(m_state == State::Compiled, "Log the graph between compile and submit");
        WG_LOG_INFO(
            LOG_RDG,
            "Graph: {} passes, {} removed, {} barriers, {} batches, {} of {} temporary textures reused, {} pool bytes",
            m_stats.pass_count,
            m_stats.removed_pass_count,
            m_stats.barrier_count,
            m_batch_count,
            m_stats.reused_texture_count,
            m_stats.texture_count,
            m_stats.pool_memory
        );
        const auto log_transitions = [](const detail::TransitionList& transitions) {
            for (const detail::TransitionNode* node = transitions.first; node != nullptr; node = node->next) {
                WG_LOG_INFO(
                    LOG_RDG,
                    "    {}: {} -> {}{}",
                    node->resource->name.view(),
                    StateText(node->before).view(),
                    StateText(node->after).view(),
                    node->discard ? ", discard" : ""
                );
            }
        };
        for (const PassNode* pass = m_first_pass; pass != nullptr; pass = pass->next) {
            WG_LOG_INFO(LOG_RDG, "  {}{}", pass->name.view(), pass->is_used ? "" : " (removed)");
            log_transitions(pass->transitions);
        }

        WG_LOG_INFO(LOG_RDG, "  final states");
        log_transitions(m_final_transitions);
        for (const ResourceNode* resource = m_first_resource; resource != nullptr; resource = resource->next) {
            if (resource->is_texture && !resource->is_imported && resource->first_pass != nullptr) {
                WG_LOG_INFO(
                    LOG_RDG,
                    "  texture {}: pool entry {}{}",
                    resource->name.view(),
                    resource->pool_index,
                    resource->is_reused ? ", reused" : ""
                );
            }
        }
    }

} // namespace wmoge::rdg
