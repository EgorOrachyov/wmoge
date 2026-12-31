// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/rhi/backend/command_checker.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/rhi/validation.hpp>

#include <algorithm>

namespace wmoge::rhi::backend {

    namespace {

        [[nodiscard]] constexpr bool is_valid_buffer_range(u64 offset, u64 size, u64 total) noexcept {
            return offset < total && size != 0 && (size == WHOLE_SIZE || size <= total - offset);
        }

        [[nodiscard]] Flags<TextureUsage> get_required_texture_usage(Flags<ResourceState> state) noexcept {
            Flags<TextureUsage> usage;
            const auto          require = [&](ResourceState bit, TextureUsage needed) {
                if (state.has(bit)) {
                    usage |= needed;
                }
            };
            require(ResourceState::CopySource, TextureUsage::CopySource);
            require(ResourceState::CopyDestination, TextureUsage::CopyDestination);
            require(ResourceState::ShaderRead, TextureUsage::Sampled);
            require(ResourceState::ShaderWrite, TextureUsage::Writable);
            require(ResourceState::RenderTarget, TextureUsage::RenderTarget);
            require(ResourceState::DepthWrite, TextureUsage::DepthStencil);
            require(ResourceState::DepthRead, TextureUsage::DepthStencil);
            return usage;
        }

        [[nodiscard]] Flags<BufferUsage> get_required_buffer_usage(Flags<ResourceState> state) noexcept {
            Flags<BufferUsage> usage;
            const auto         require = [&](ResourceState bit, BufferUsage needed) {
                if (state.has(bit)) {
                    usage |= needed;
                }
            };
            require(ResourceState::CopySource, BufferUsage::CopySource);
            require(ResourceState::CopyDestination, BufferUsage::CopyDestination);
            require(ResourceState::ShaderRead, BufferUsage::ShaderRead);
            require(ResourceState::ShaderWrite, BufferUsage::ShaderWrite);
            require(ResourceState::IndexBuffer, BufferUsage::Index);
            require(ResourceState::IndirectArguments, BufferUsage::IndirectArguments);
            return usage;
        }

        [[nodiscard]] Extent3D get_extent(const TextureInfo& texture, const TextureViewInfo& view) noexcept {
            return get_mip_extent(texture.desc.extent, view.range.base_mip);
        }

    } // namespace

    void CommandChecker::begin() noexcept {
        WG_VERIFY(m_state == State::Free, "The command buffer is still in use");
        m_state              = State::Recording;
        m_has_pipeline       = false;
        m_is_compute         = false;
        m_is_rendering       = false;
        m_has_viewport       = false;
        m_has_scissor        = false;
        m_has_index_buffer   = false;
        m_bound_sets         = {};
        m_stats              = {};
        m_has_root_constants = false;
        m_region_depth       = 0;
    }

    void CommandChecker::close() noexcept {
        WG_ASSERT(m_state == State::Recording, "The command buffer is already closed");
        WG_ASSERT(m_resources.is_lost() || !m_is_rendering, "End rendering before closing the command buffer");
        WG_ASSERT(m_resources.is_lost() || m_region_depth == 0, "End all regions before closing the command buffer");
        m_state = State::Closed;
    }

    bool CommandChecker::barrier(Span<const Barrier> barriers) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.barriers, barriers.size());
        for (const Barrier& barrier : barriers) {
            WG_ASSERT(validate(barrier).is_ok(), "Invalid barrier");
            WG_ASSERT(
                barrier.source_queue == barrier.destination_queue || barrier.source_queue == m_queue
                    || barrier.destination_queue == m_queue,
                "Record queue transfers on the source and the destination queue"
            );

            [[maybe_unused]] const Flags<ResourceState> states = barrier.before | barrier.after;
            if (barrier.texture) {
                [[maybe_unused]] const TextureInfo texture = m_resources.get_info(barrier.texture);
                WG_ASSERT(is_valid_range(barrier.texture_range, texture.desc), "Barrier range exceeds the texture");
                WG_ASSERT(
                    texture.desc.usage.has_all(get_required_texture_usage(states)),
                    "The texture lacks the usage for a state"
                );
                WG_ASSERT(
                    texture.is_swapchain || !states.has(ResourceState::Present),
                    "Only swapchain images can be presented"
                );
            } else if (barrier.buffer) {
                [[maybe_unused]] const BufferInfo   buffer = m_resources.get_info(barrier.buffer);
                [[maybe_unused]] const BufferRange& range  = barrier.buffer_range;
                WG_ASSERT(
                    is_valid_buffer_range(range.offset, range.size, buffer.size),
                    "Barrier range exceeds the buffer"
                );
                WG_ASSERT(
                    buffer.usage.has_all(get_required_buffer_usage(states)),
                    "The buffer lacks the usage for a state"
                );
            }
        }
        return true;
    }

    bool CommandChecker::begin_rendering(const RenderingDesc& desc) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        WG_ASSERT(m_queue == QueueType::Graphics, "Render on the graphics queue");
        WG_VERIFY(desc.colors.size() <= MAX_COLOR_TARGETS, "Too many color attachments");
        WG_ASSERT(!desc.colors.empty() || desc.depth.view, "Rendering needs an attachment");

        Extent3D   extent;
        const auto add_attachment = [&](TextureViewHandle handle, [[maybe_unused]] TextureUsage usage) {
            const TextureViewInfo view    = m_resources.get_info(handle);
            const TextureInfo     texture = m_resources.get_info(view.texture);
            const Extent3D        size    = get_extent(texture, view);
            WG_ASSERT(texture.desc.usage.has(usage), "The texture lacks the attachment usage");
            WG_ASSERT(extent.width == 0 || extent == size, "Attachments differ in size");
            extent = size;
            return texture.desc.format;
        };

        m_color_count = 0;
        for (const ColorAttachment& color : desc.colors) {
            m_color_formats[m_color_count++] = add_attachment(color.view, TextureUsage::RenderTarget);
        }

        m_depth_format =
            desc.depth.view ? add_attachment(desc.depth.view, TextureUsage::DepthStencil) : Format::Undefined;
        m_is_depth_read_only = desc.depth.is_read_only;
        m_is_rendering       = true;
        WG_ASSERT(
            !m_is_depth_read_only
                || (desc.depth.depth_load == LoadOp::Load && desc.depth.stencil_load != LoadOp::Clear),
            "Read-only depth must be loaded"
        );
        return true;
    }

    bool CommandChecker::end_rendering() noexcept {
        if (!can_record()) {
            return false;
        }

        WG_ASSERT(m_is_rendering, "Rendering has not begun");
        m_is_rendering = false;
        return true;
    }

    bool CommandChecker::bind_pipeline(GraphicsPipelineHandle pipeline) noexcept {
        if (!can_record()) {
            return false;
        }

        WG_ASSERT(m_queue == QueueType::Graphics, "Graphics pipelines need the graphics queue");
        set_pipeline(m_resources.get_info(pipeline), false);
        return true;
    }

    bool CommandChecker::bind_pipeline(ComputePipelineHandle pipeline) noexcept {
        if (!can_record()) {
            return false;
        }

        WG_ASSERT(m_queue != QueueType::Transfer, "The transfer queue cannot compute");
        set_pipeline(m_resources.get_info(pipeline), true);
        return true;
    }

    bool CommandChecker::bind_resources(u32 set, Span<const ResourceBinding> bindings) noexcept {
        if (!can_record()) {
            return false;
        }

        const u32 index = set - FIRST_RESOURCE_SET; // Wraps around for set 0.
        WG_VERIFY(index < RESOURCE_SET_COUNT, "Bind resources to set 1 or 2");
        WG_ASSERT(m_has_pipeline, "Bind a pipeline before its resources");
        const SetLayout&     layout = m_pipeline.layout.sets[index];
        [[maybe_unused]] u32 slots  = 0;
        for (const ResourceBinding& binding : bindings) {
            check_binding(layout, binding);
            WG_ASSERT((slots & (1u << binding.slot)) == 0, "A slot is bound twice");
            slots |= 1u << (binding.slot % MAX_BINDINGS);
        }

        WG_ASSERT(slots == layout.slots, "Bind every slot that the pipeline declares in the set");
        m_bound_sets[index] = true;
        count(m_stats.resource_binds);
        return true;
    }

    bool CommandChecker::set_root_constants([[maybe_unused]] Span<const byte> constants) noexcept {
        if (!can_record()) {
            return false;
        }

        WG_ASSERT(m_has_pipeline, "Bind a pipeline before its root constants");
        WG_ASSERT(
            constants.size() == m_pipeline.layout.root_constant_size,
            "The size of the root constants differs from the pipeline"
        );
        m_has_root_constants = true;
        return true;
    }

    bool CommandChecker::set_viewport([[maybe_unused]] const Viewport& viewport) noexcept {
        if (!can_record()) {
            return false;
        }

        WG_ASSERT(viewport.width > 0.0f && viewport.height > 0.0f, "Empty viewport");
        WG_ASSERT(
            viewport.min_depth >= 0.0f && viewport.min_depth <= 1.0f && viewport.max_depth >= 0.0f
                && viewport.max_depth <= 1.0f,
            "The depth range must lie between 0 and 1"
        );
        m_has_viewport = true;
        return true;
    }

    bool CommandChecker::set_scissor() noexcept {
        if (!can_record()) {
            return false;
        }

        m_has_scissor = true;
        return true;
    }

    bool CommandChecker::bind_index_buffer(BufferHandle buffer, u64 offset, IndexFormat format) noexcept {
        if (!can_record()) {
            return false;
        }

        const u32 index_size = get_index_size(format);
        WG_ASSERT(offset % index_size == 0, "Misaligned index buffer offset");
        check_buffer(buffer, BufferUsage::Index, offset, index_size);
        m_has_index_buffer = true;
        return true;
    }

    bool CommandChecker::draw() noexcept {
        if (!can_record()) {
            return false;
        }

        count(m_stats.draws);
        check_draw(false);
        return true;
    }

    bool CommandChecker::draw_indexed() noexcept {
        if (!can_record()) {
            return false;
        }

        count(m_stats.draws);
        check_indexed_draw();
        return true;
    }

    bool CommandChecker::draw_indirect(const IndirectDrawDesc& desc) noexcept {
        if (!can_record()) {
            return false;
        }

        count(m_stats.draws);
        check_draw(false);
        check_indirect_draw(desc, sizeof(DrawArguments));
        return true;
    }

    bool CommandChecker::draw_indexed_indirect(const IndirectDrawDesc& desc) noexcept {
        if (!can_record()) {
            return false;
        }

        count(m_stats.draws);
        check_indexed_draw();
        check_indirect_draw(desc, sizeof(DrawIndexedArguments));
        return true;
    }

    bool CommandChecker::draw_mesh(
        [[maybe_unused]] u32 group_count_x,
        [[maybe_unused]] u32 group_count_y,
        [[maybe_unused]] u32 group_count_z
    ) noexcept {
        if (!can_record()) {
            return false;
        }

        count(m_stats.draws);
        check_draw(true);
        [[maybe_unused]] const u64 limit = m_resources.get_caps().max_mesh_groups;
        WG_ASSERT(
            group_count_x <= limit && group_count_y <= limit && group_count_z <= limit
                && static_cast<u64>(group_count_x) * group_count_y <= limit
                && static_cast<u64>(group_count_x) * group_count_y * group_count_z <= limit,
            "Too many mesh shader groups"
        );
        return true;
    }

    bool CommandChecker::draw_mesh_indirect(const IndirectDrawDesc& desc) noexcept {
        if (!can_record()) {
            return false;
        }

        count(m_stats.draws);
        check_draw(true);
        check_indirect_draw(desc, sizeof(DispatchArguments));
        return true;
    }

    bool CommandChecker::dispatch(
        [[maybe_unused]] u32 group_count_x,
        [[maybe_unused]] u32 group_count_y,
        [[maybe_unused]] u32 group_count_z
    ) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.dispatches);
        WG_ASSERT(m_has_pipeline && m_is_compute, "Bind a compute pipeline before dispatching");
        check_pipeline_inputs();
        WG_ASSERT(
            std::max({group_count_x, group_count_y, group_count_z}) <= m_resources.get_caps().max_dispatch_groups,
            "Too many thread groups"
        );
        return true;
    }

    bool CommandChecker::dispatch_indirect(BufferHandle arguments, u64 offset) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.dispatches);
        WG_ASSERT(m_has_pipeline && m_is_compute, "Bind a compute pipeline before dispatching");
        check_pipeline_inputs();
        WG_ASSERT(offset % 4 == 0, "Misaligned indirect arguments");
        check_buffer(arguments, BufferUsage::IndirectArguments, offset, sizeof(DispatchArguments));
        return true;
    }

    bool CommandChecker::copy_buffer(const BufferCopy& copy) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.copies);
        check_buffer(copy.source, BufferUsage::CopySource, copy.source_offset, copy.size);
        check_buffer(copy.destination, BufferUsage::CopyDestination, copy.destination_offset, copy.size);
        WG_ASSERT(copy.size != WHOLE_SIZE, "Name the size of a buffer copy");
        WG_ASSERT(
            copy.source != copy.destination || copy.source_offset + copy.size <= copy.destination_offset
                || copy.destination_offset + copy.size <= copy.source_offset,
            "Copied ranges overlap"
        );
        return true;
    }

    bool CommandChecker::copy_buffer_to_texture(const BufferTextureCopy& copy) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.copies);
        check_buffer_texture_copy(copy, BufferUsage::CopySource, TextureUsage::CopyDestination);
        return true;
    }

    bool CommandChecker::copy_texture_to_buffer(const BufferTextureCopy& copy) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.copies);
        check_buffer_texture_copy(copy, BufferUsage::CopyDestination, TextureUsage::CopySource);
        return true;
    }

    bool CommandChecker::copy_texture(const TextureCopy& copy) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.copies);
        const TextureRegion destination{
            .texture     = copy.destination,
            .mip         = copy.destination_mip,
            .base_layer  = copy.destination_base_layer,
            .layer_count = copy.source.layer_count,
            .offset      = copy.destination_offset,
            .extent      = check_region(copy.source, TextureUsage::CopySource),
        };
        check_region(destination, TextureUsage::CopyDestination);
        WG_ASSERT(
            m_resources.get_info(copy.source.texture).desc.format == m_resources.get_info(copy.destination).desc.format,
            "Copied textures differ in format"
        );
        return true;
    }

    bool CommandChecker::fill_buffer(BufferHandle buffer, u64 offset, u64 size) noexcept {
        if (!can_record_outside_rendering()) {
            return false;
        }

        count(m_stats.copies);
        WG_ASSERT(offset % 4 == 0 && (size == WHOLE_SIZE || size % 4 == 0), "Misaligned fill");
        check_buffer(buffer, BufferUsage::CopyDestination, offset, size);
        return true;
    }

    bool CommandChecker::begin_region() noexcept {
        if (!can_record()) {
            return false;
        }

        ++m_region_depth;
        return true;
    }

    bool CommandChecker::end_region() noexcept {
        if (!can_record()) {
            return false;
        }

        WG_ASSERT(m_region_depth != 0, "No region has begun");
        --m_region_depth;
        return true;
    }

    bool CommandChecker::can_record() const noexcept {
        WG_ASSERT(m_state == State::Recording, "The command buffer is not recording");
        return !m_resources.is_lost();
    }

    bool CommandChecker::can_record_outside_rendering() const noexcept {
        const bool result = can_record();
        WG_ASSERT(!result || !m_is_rendering, "The command is not allowed during rendering");
        return result;
    }

    void CommandChecker::set_pipeline(const PipelineInfo& pipeline, bool is_compute) noexcept {
        bool is_compatible = m_has_pipeline && m_is_compute == is_compute;
        for (u32 set = 0; set < RESOURCE_SET_COUNT; ++set) {
            is_compatible     = is_compatible && m_pipeline.layout.sets[set] == pipeline.layout.sets[set];
            m_bound_sets[set] = m_bound_sets[set] && is_compatible;
        }

        m_pipeline           = pipeline;
        m_has_pipeline       = true;
        m_is_compute         = is_compute;
        m_has_root_constants = false;
    }

    void CommandChecker::check_binding(
        [[maybe_unused]] const SetLayout& layout,
        const ResourceBinding&            binding
    ) const noexcept {
        WG_ASSERT(
            binding.slot < MAX_BINDINGS && (layout.slots & (1u << binding.slot)) != 0
                && layout.types[binding.slot] == binding.type,
            "The binding does not match the pipeline"
        );
        switch (binding.type) {
            case BindingType::SampledTexture:
            case BindingType::WritableTexture: {
                [[maybe_unused]] const TextureInfo texture =
                    m_resources.get_info(m_resources.get_info(binding.texture).texture);
                [[maybe_unused]] const bool is_read = binding.type == BindingType::SampledTexture;
                WG_ASSERT(
                    texture.desc.usage.has(is_read ? TextureUsage::Sampled : TextureUsage::Writable),
                    "The texture lacks the usage for its binding"
                );
                break;
            }
            case BindingType::Buffer:
                check_buffer_binding(binding, BufferUsage::ShaderRead);
                break;
            case BindingType::WritableBuffer:
                check_buffer_binding(binding, BufferUsage::ShaderWrite);
                break;
            case BindingType::Sampler:
                m_resources.verify(binding.sampler);
                break;
        }
    }

    void CommandChecker::check_buffer_binding(const ResourceBinding& binding, BufferUsage usage) const noexcept {
        check_buffer(binding.buffer, usage, binding.offset, binding.size);
        WG_ASSERT(binding.offset % BUFFER_BINDING_ALIGNMENT == 0, "Misaligned buffer binding");
        WG_ASSERT(
            std::min(binding.size, m_resources.get_info(binding.buffer).size - binding.offset)
                <= m_resources.get_caps().max_buffer_range,
            "The buffer binding is too large"
        );
    }

    void CommandChecker::check_pipeline_inputs() const noexcept {
        for (u32 set = 0; set < RESOURCE_SET_COUNT; ++set) {
            WG_ASSERT(
                m_bound_sets[set] || m_pipeline.layout.sets[set].slots == 0,
                "The pipeline needs bound resources"
            );
        }

        WG_ASSERT(
            m_has_root_constants || m_pipeline.layout.root_constant_size == 0,
            "The pipeline needs root constants"
        );
    }

    void CommandChecker::check_draw([[maybe_unused]] bool is_mesh) const noexcept {
        WG_ASSERT(m_is_rendering, "Begin rendering before drawing");
        WG_ASSERT(m_has_pipeline && !m_is_compute, "Bind a graphics pipeline before drawing");
        WG_ASSERT(m_pipeline.is_mesh == is_mesh, "Mesh draws need a mesh shader, other draws a vertex shader");
        WG_ASSERT(m_has_viewport && m_has_scissor, "Set the viewport and scissor before drawing");
        check_pipeline_inputs();
        WG_ASSERT(
            m_pipeline.depth_format == m_depth_format && m_pipeline.color_count == m_color_count
                && std::equal(
                    m_color_formats.begin(),
                    m_color_formats.begin() + m_color_count,
                    m_pipeline.color_formats.begin()
                ),
            "The attachment formats differ from the pipeline"
        );
        WG_ASSERT(!m_is_depth_read_only || !m_pipeline.writes_depth, "The pipeline writes read-only depth");
    }

    void CommandChecker::check_indexed_draw() const noexcept {
        check_draw(false);
        WG_ASSERT(m_has_index_buffer, "Bind an index buffer before indexed draws");
    }

    void CommandChecker::check_indirect_draw(const IndirectDrawDesc& desc, u32 entry_size) const noexcept {
        const u32 stride = desc.stride == 0 ? entry_size : desc.stride;
        WG_ASSERT(
            stride >= entry_size && stride % 4 == 0 && desc.offset % 4 == 0 && desc.count_offset % 4 == 0,
            "Misaligned indirect arguments"
        );
        WG_ASSERT(desc.draw_count <= m_resources.get_caps().max_draw_count, "Too many indirect draws");
        if (desc.draw_count != 0) {
            const u64 size = static_cast<u64>(stride) * (desc.draw_count - 1) + entry_size;
            check_buffer(desc.arguments, BufferUsage::IndirectArguments, desc.offset, size);
        }

        if (desc.count) {
            check_buffer(desc.count, BufferUsage::IndirectArguments, desc.count_offset, sizeof(u32));
        }
    }

    void CommandChecker::check_buffer(
        BufferHandle                 buffer,
        [[maybe_unused]] BufferUsage usage,
        [[maybe_unused]] u64         offset,
        [[maybe_unused]] u64         size
    ) const noexcept {
        [[maybe_unused]] const BufferInfo state = m_resources.get_info(buffer);
        WG_ASSERT(state.usage.has(usage), "The buffer lacks the usage for the command");
        WG_ASSERT(is_valid_buffer_range(offset, size, state.size), "The range exceeds the buffer");
    }

    void CommandChecker::check_buffer_texture_copy(
        const BufferTextureCopy& copy,
        BufferUsage              buffer_usage,
        TextureUsage             texture_usage
    ) const noexcept {
        const Extent3D extent = check_region(copy.region, texture_usage);
        const Format   format = m_resources.get_info(copy.region.texture).desc.format;
        const u64 size = get_region_size(format, extent.width, extent.height, extent.depth) * copy.region.layer_count;
        WG_ASSERT(!get_format_info(format).has_stencil, "Copies between buffers and stencil formats are unsupported");
        WG_ASSERT(copy.buffer_offset % 16 == 0, "Misaligned buffer offset");
        check_buffer(copy.buffer, buffer_usage, copy.buffer_offset, size);
    }

    Extent3D
    CommandChecker::check_region(const TextureRegion& region, [[maybe_unused]] TextureUsage usage) const noexcept {
        const TextureDesc                   desc = m_resources.get_info(region.texture).desc;
        [[maybe_unused]] const TextureRange range{region.mip, 1, region.base_layer, region.layer_count};
        WG_ASSERT(desc.usage.has(usage), "The texture lacks the usage for the command");
        WG_ASSERT(region.layer_count != ALL_REMAINING && is_valid_range(range, desc), "The region exceeds the texture");

        const Extent3D mip    = get_mip_extent(desc.extent, region.mip);
        const Offset3D offset = region.offset;
        WG_ASSERT(offset.x < mip.width && offset.y < mip.height && offset.z < mip.depth, "The region exceeds the mip");
        const Extent3D rest{mip.width - offset.x, mip.height - offset.y, mip.depth - offset.z};
        const Extent3D extent = region.extent.width == 0 ? rest : region.extent;
        WG_ASSERT(
            extent.width <= rest.width && extent.height <= rest.height && extent.depth <= rest.depth
                && extent.height != 0 && extent.depth != 0,
            "The region exceeds the mip"
        );

        [[maybe_unused]] const u32 block = get_format_info(desc.format).block_extent;
        WG_ASSERT(
            offset.x % block == 0 && offset.y % block == 0 && (extent.width % block == 0 || extent.width == rest.width)
                && (extent.height % block == 0 || extent.height == rest.height),
            "Copy whole blocks of compressed textures"
        );
        return extent;
    }

} // namespace wmoge::rhi::backend
