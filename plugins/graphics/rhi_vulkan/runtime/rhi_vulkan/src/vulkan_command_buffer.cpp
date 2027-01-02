// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_command_buffer_internal.hpp"

#include "vulkan_conversion_internal.hpp"
#include "vulkan_device_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/rhi/validation.hpp>

#include <algorithm>

namespace wmoge::rhi_vulkan {

    namespace {

        [[nodiscard]] rhi::Extent3D
        get_extent(const rhi::TextureRegion& region, const rhi::TextureDesc& desc) noexcept {
            if (region.extent.width != 0) {
                return region.extent;
            }

            const rhi::Extent3D mip = rhi::get_mip_extent(desc.extent, region.mip);
            return {mip.width - region.offset.x, mip.height - region.offset.y, mip.depth - region.offset.z};
        }

        [[nodiscard]] VkOffset3D to_vulkan(const rhi::Offset3D& offset) noexcept {
            return {static_cast<i32>(offset.x), static_cast<i32>(offset.y), static_cast<i32>(offset.z)};
        }

        [[nodiscard]] VkBufferImageCopy
        to_vulkan(const rhi::BufferTextureCopy& copy, const rhi::TextureDesc& desc) noexcept {
            const rhi::TextureRegion& region = copy.region;
            const rhi::Extent3D       extent = get_extent(region, desc);
            VkBufferImageCopy         result{};
            result.bufferOffset     = copy.buffer_offset;
            result.imageSubresource = {get_aspects(desc.format), region.mip, region.base_layer, region.layer_count};
            result.imageOffset      = to_vulkan(region.offset);
            result.imageExtent      = {extent.width, extent.height, extent.depth};
            return result;
        }

        /** @brief Collects barriers and records them in batches. */
        class BarrierBatch {
        public:
            BarrierBatch(const VolkDeviceTable& table, VkCommandBuffer command_buffer) noexcept
                : m_table(table),
                  m_command_buffer(command_buffer) {}

            void add(const VkImageMemoryBarrier2& barrier) noexcept {
                if (m_images.full()) {
                    flush();
                }

                m_images.push_back(barrier);
            }

            void add(const VkBufferMemoryBarrier2& barrier) noexcept {
                if (m_buffers.full()) {
                    flush();
                }

                m_buffers.push_back(barrier);
            }

            void flush() noexcept {
                if (m_images.empty() && m_buffers.empty()) {
                    return;
                }

                VkDependencyInfo info{};
                info.sType                    = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                info.bufferMemoryBarrierCount = static_cast<u32>(m_buffers.size());
                info.pBufferMemoryBarriers    = m_buffers.data();
                info.imageMemoryBarrierCount  = static_cast<u32>(m_images.size());
                info.pImageMemoryBarriers     = m_images.data();
                m_table.vkCmdPipelineBarrier2(m_command_buffer, &info);
                m_images.clear();
                m_buffers.clear();
            }

        private:
            static constexpr usize MAX_BARRIERS = 32;

            const VolkDeviceTable&                           m_table;
            VkCommandBuffer                                  m_command_buffer;
            FixedArray<VkImageMemoryBarrier2, MAX_BARRIERS>  m_images;
            FixedArray<VkBufferMemoryBarrier2, MAX_BARRIERS> m_buffers;
        };

    } // namespace

    VulkanCommandBuffer::VulkanCommandBuffer(VulkanDevice& device, rhi::QueueType queue) noexcept
        : m_device(device),
          m_context(device.get_context()),
          m_table(m_context.get_table()),
          m_checker(device, queue) {}

    void VulkanCommandBuffer::begin(VkCommandBuffer native, VulkanSetAllocator& sets) noexcept {
        m_checker.begin();
        m_native  = native;
        m_sets    = &sets;
        m_layout  = {};
        m_regions = {};

        m_writes_readback = false;
        if (m_context.is_lost()) {
            m_status = StatusCode::DeviceLost;
            return;
        }

        VkCommandBufferBeginInfo info{};
        info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        m_status   = m_context.check(m_table.vkBeginCommandBuffer(m_native, &info), "begin a command buffer");
        if (!m_status || get_queue() == rhi::QueueType::Transfer) {
            return;
        }

        const VkDescriptorSet  bindless = m_device.get_bindless_set();
        const VkPipelineLayout layout   = m_device.get_base_layout();
        const auto             bind     = [&](VkPipelineBindPoint bind_point) {
            m_table.vkCmdBindDescriptorSets(m_native, bind_point, layout, 0, 1, &bindless, 0, nullptr);
        };
        bind(VK_PIPELINE_BIND_POINT_COMPUTE);
        if (get_queue() == rhi::QueueType::Graphics) {
            bind(VK_PIPELINE_BIND_POINT_GRAPHICS);
        }
    }

    void VulkanCommandBuffer::close() noexcept {
        m_checker.close();
        if (m_status && !m_context.is_lost()) {
            if (m_writes_readback) {
                make_visible_to_host();
            }

            m_status = m_context.check(m_table.vkEndCommandBuffer(m_native), "end a command buffer");
        }
    }

    void VulkanCommandBuffer::barrier(Span<const rhi::Barrier> barriers) noexcept {
        if (!can_record(m_checker.barrier(barriers))) {
            return;
        }

        // Matches the stages in which submissions wait for an acquired image.
        constexpr VkPipelineStageFlags2 SWAPCHAIN_STAGES =
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;

        BarrierBatch batch(m_table, m_native);
        for (const rhi::Barrier& barrier : barriers) {
            const u32  source_family      = m_context.get_family(barrier.source_queue);
            const u32  destination_family = m_context.get_family(barrier.destination_queue);
            const bool is_transfer        = source_family != destination_family;
            const bool is_destination =
                barrier.source_queue != barrier.destination_queue && get_queue() == barrier.destination_queue;
            if (is_destination && !is_transfer) {
                continue; // Both queue types share a queue, so the source has already done everything.
            }

            StateAccess before = to_access(barrier.before, barrier.before_stages);
            StateAccess after  = to_access(barrier.after, barrier.after_stages);
            if (is_transfer) {
                // The semaphore between both submissions connects the two halves.
                (is_destination ? before : after) = {.stages = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT};
            }

            if (barrier.buffer) {
                VkBufferMemoryBarrier2 native{};
                native.sType               = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
                native.srcStageMask        = before.stages;
                native.srcAccessMask       = before.access;
                native.dstStageMask        = after.stages;
                native.dstAccessMask       = after.access;
                native.srcQueueFamilyIndex = is_transfer ? source_family : VK_QUEUE_FAMILY_IGNORED;
                native.dstQueueFamilyIndex = is_transfer ? destination_family : VK_QUEUE_FAMILY_IGNORED;
                native.buffer              = m_device.get(barrier.buffer).handle;
                native.offset              = barrier.buffer_range.offset;
                native.size                = barrier.buffer_range.size;
                batch.add(native);
                continue;
            }

            const VulkanTexture& texture = m_device.get(barrier.texture);
            if (texture.is_swapchain && (barrier.before.empty() || barrier.before.has(rhi::ResourceState::Present))) {
                before.stages = SWAPCHAIN_STAGES;
            }

            const rhi::TextureRange range = rhi::resolve(barrier.texture_range, texture.desc);
            VkImageMemoryBarrier2   native{};
            native.sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            native.srcStageMask  = before.stages;
            native.srcAccessMask = before.access;
            native.dstStageMask  = after.stages;
            native.dstAccessMask = after.access;
            native.oldLayout =
                barrier.discard ? VK_IMAGE_LAYOUT_UNDEFINED : to_layout(barrier.before, texture.read_layout);
            native.newLayout           = to_layout(barrier.after, texture.read_layout);
            native.srcQueueFamilyIndex = is_transfer ? source_family : VK_QUEUE_FAMILY_IGNORED;
            native.dstQueueFamilyIndex = is_transfer ? destination_family : VK_QUEUE_FAMILY_IGNORED;
            native.image               = texture.handle;
            native.subresourceRange    = {
                get_aspects(texture.desc.format),
                range.base_mip,
                range.mip_count,
                range.base_layer,
                range.layer_count,
            };
            batch.add(native);
        }

        batch.flush();
    }

    void VulkanCommandBuffer::begin_rendering(const rhi::RenderingDesc& desc) noexcept {
        if (!can_record(m_checker.begin_rendering(desc))) {
            return;
        }

        rhi::Extent3D extent;
        u32           layer_count    = rhi::ALL_REMAINING;
        const auto    add_attachment = [&](rhi::TextureViewHandle handle) {
            const VulkanTextureView&  view    = m_device.get(handle);
            const VulkanTexture&      texture = m_device.get(view.texture);
            VkRenderingAttachmentInfo info{};
            info.sType       = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            info.imageView   = view.native.target;
            info.imageLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
            extent           = rhi::get_mip_extent(texture.desc.extent, view.range.base_mip);
            layer_count      = std::min(layer_count, view.range.layer_count);
            return info;
        };

        FixedArray<VkRenderingAttachmentInfo, rhi::MAX_COLOR_TARGETS> colors;
        for (const rhi::ColorAttachment& color : desc.colors) {
            VkRenderingAttachmentInfo& info = colors.push_back(add_attachment(color.view));
            info.loadOp                     = to_vulkan(color.load);
            info.storeOp                    = to_vulkan(color.store);
            std::ranges::copy(color.clear_color, info.clearValue.color.float32);
        }

        VkRenderingAttachmentInfo depth{};
        VkRenderingAttachmentInfo stencil{};
        bool                      has_stencil = false;
        if (desc.depth.view) {
            const VulkanTexture& texture  = m_device.get(m_device.get(desc.depth.view).texture);
            depth                         = add_attachment(desc.depth.view);
            depth.clearValue.depthStencil = {desc.depth.clear_depth, desc.depth.clear_stencil};
            stencil                       = depth;
            has_stencil                   = rhi::get_format_info(texture.desc.format).has_stencil;
            if (desc.depth.is_read_only) {
                depth.imageLayout = texture.read_layout;
                depth.loadOp      = VK_ATTACHMENT_LOAD_OP_LOAD;
                depth.storeOp     = VK_ATTACHMENT_STORE_OP_NONE;
                stencil           = depth;
            } else {
                depth.loadOp    = to_vulkan(desc.depth.depth_load);
                depth.storeOp   = to_vulkan(desc.depth.depth_store);
                stencil.loadOp  = to_vulkan(desc.depth.stencil_load);
                stencil.storeOp = to_vulkan(desc.depth.stencil_store);
            }
        }

        VkRenderingInfo info{};
        info.sType                = VK_STRUCTURE_TYPE_RENDERING_INFO;
        info.renderArea.extent    = {extent.width, extent.height};
        info.layerCount           = layer_count;
        info.colorAttachmentCount = static_cast<u32>(colors.size());
        info.pColorAttachments    = colors.data();
        info.pDepthAttachment     = desc.depth.view ? &depth : nullptr;
        info.pStencilAttachment   = has_stencil ? &stencil : nullptr;
        m_table.vkCmdBeginRendering(m_native, &info);
    }

    void VulkanCommandBuffer::end_rendering() noexcept {
        if (can_record(m_checker.end_rendering())) {
            m_table.vkCmdEndRendering(m_native);
        }
    }

    void VulkanCommandBuffer::bind_pipeline(rhi::GraphicsPipelineHandle pipeline) noexcept {
        if (can_record(m_checker.bind_pipeline(pipeline))) {
            set_pipeline(m_device.get(pipeline), VK_PIPELINE_BIND_POINT_GRAPHICS);
        }
    }

    void VulkanCommandBuffer::bind_pipeline(rhi::ComputePipelineHandle pipeline) noexcept {
        if (can_record(m_checker.bind_pipeline(pipeline))) {
            set_pipeline(m_device.get(pipeline), VK_PIPELINE_BIND_POINT_COMPUTE);
        }
    }

    void VulkanCommandBuffer::bind_resources(u32 set, Span<const rhi::ResourceBinding> bindings) noexcept {
        if (!can_record(m_checker.bind_resources(set, bindings)) || bindings.empty()) {
            return;
        }

        const Result<VkDescriptorSet> allocated = m_sets->allocate(m_layout.sets[set - rhi::FIRST_RESOURCE_SET]);
        if (!allocated) {
            m_status = allocated.status();
            return;
        }

        const VkDescriptorSet                                 native = allocated.value();
        FixedArray<VkDescriptorImageInfo, rhi::MAX_BINDINGS>  images;
        FixedArray<VkDescriptorBufferInfo, rhi::MAX_BINDINGS> buffers;
        FixedArray<VkWriteDescriptorSet, rhi::MAX_BINDINGS>   writes;
        for (const rhi::ResourceBinding& binding : bindings) {
            VkWriteDescriptorSet write{};
            write.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet          = native;
            write.dstBinding      = binding.slot;
            write.descriptorCount = 1;
            write.descriptorType  = to_vulkan(binding.type);
            switch (binding.type) {
                case rhi::BindingType::SampledTexture: {
                    const VulkanTextureView& view = m_device.get(binding.texture);
                    write.pImageInfo = &images.push_back({VK_NULL_HANDLE, view.native.sampled, view.read_layout});
                    break;
                }
                case rhi::BindingType::WritableTexture: {
                    const VulkanTextureView& view = m_device.get(binding.texture);
                    write.pImageInfo = &images.push_back({VK_NULL_HANDLE, view.native.target, VK_IMAGE_LAYOUT_GENERAL});
                    break;
                }
                case rhi::BindingType::Buffer:
                    write.pBufferInfo =
                        &buffers.push_back({m_device.get(binding.buffer).handle, binding.offset, binding.size});
                    break;
                case rhi::BindingType::WritableBuffer:
                    write.pBufferInfo =
                        &buffers.push_back({get_written_buffer(binding.buffer), binding.offset, binding.size});
                    break;
                case rhi::BindingType::Sampler:
                    write.pImageInfo = &images.push_back(
                        {m_device.get(binding.sampler).handle, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}
                    );
                    break;
            }

            writes.push_back(write);
        }

        m_table
            .vkUpdateDescriptorSets(m_context.get_device(), static_cast<u32>(writes.size()), writes.data(), 0, nullptr);
        m_table.vkCmdBindDescriptorSets(m_native, m_bind_point, m_layout.pipeline, set, 1, &native, 0, nullptr);
    }

    void VulkanCommandBuffer::set_root_constants(Span<const byte> constants) noexcept {
        if (can_record(m_checker.set_root_constants(constants)) && !constants.empty()) {
            m_table.vkCmdPushConstants(
                m_native,
                m_layout.pipeline,
                VK_SHADER_STAGE_ALL,
                0,
                static_cast<u32>(constants.size()),
                constants.data()
            );
        }
    }

    void VulkanCommandBuffer::set_viewport(const rhi::Viewport& viewport) noexcept {
        if (can_record(m_checker.set_viewport(viewport))) {
            // The negative height makes the Y axis point up like in the engine.
            const VkViewport native{
                viewport.x,
                viewport.y + viewport.height,
                viewport.width,
                -viewport.height,
                viewport.min_depth,
                viewport.max_depth,
            };
            m_table.vkCmdSetViewport(m_native, 0, 1, &native);
        }
    }

    void VulkanCommandBuffer::set_scissor(const rhi::ScissorRect& scissor) noexcept {
        if (can_record(m_checker.set_scissor())) {
            const VkRect2D native{
                {static_cast<i32>(scissor.x), static_cast<i32>(scissor.y)},
                {scissor.width, scissor.height},
            };
            m_table.vkCmdSetScissor(m_native, 0, 1, &native);
        }
    }

    void
    VulkanCommandBuffer::bind_index_buffer(rhi::BufferHandle buffer, u64 offset, rhi::IndexFormat format) noexcept {
        if (can_record(m_checker.bind_index_buffer(buffer, offset, format))) {
            const VkIndexType type = format == rhi::IndexFormat::Uint16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
            m_table.vkCmdBindIndexBuffer(m_native, m_device.get(buffer).handle, offset, type);
        }
    }

    void
    VulkanCommandBuffer::draw(u32 vertex_count, u32 instance_count, u32 first_vertex, u32 first_instance) noexcept {
        if (can_record(m_checker.draw())) {
            m_table.vkCmdDraw(m_native, vertex_count, instance_count, first_vertex, first_instance);
        }
    }

    void VulkanCommandBuffer::draw_indexed(
        u32 index_count,
        u32 instance_count,
        u32 first_index,
        i32 vertex_offset,
        u32 first_instance
    ) noexcept {
        if (can_record(m_checker.draw_indexed())) {
            m_table.vkCmdDrawIndexed(m_native, index_count, instance_count, first_index, vertex_offset, first_instance);
        }
    }

    void VulkanCommandBuffer::draw_indirect(const rhi::IndirectDrawDesc& desc) noexcept {
        if (!can_record(m_checker.draw_indirect(desc))) {
            return;
        }

        const VkBuffer arguments = m_device.get(desc.arguments).handle;
        const u32      stride    = desc.stride == 0 ? u32{sizeof(rhi::DrawArguments)} : desc.stride;
        if (desc.count) {
            const VkBuffer count = m_device.get(desc.count).handle;
            m_table.vkCmdDrawIndirectCount(
                m_native,
                arguments,
                desc.offset,
                count,
                desc.count_offset,
                desc.draw_count,
                stride
            );
        } else {
            m_table.vkCmdDrawIndirect(m_native, arguments, desc.offset, desc.draw_count, stride);
        }
    }

    void VulkanCommandBuffer::draw_indexed_indirect(const rhi::IndirectDrawDesc& desc) noexcept {
        if (!can_record(m_checker.draw_indexed_indirect(desc))) {
            return;
        }

        const VkBuffer arguments = m_device.get(desc.arguments).handle;
        const u32      stride    = desc.stride == 0 ? u32{sizeof(rhi::DrawIndexedArguments)} : desc.stride;
        if (desc.count) {
            const VkBuffer count = m_device.get(desc.count).handle;
            m_table.vkCmdDrawIndexedIndirectCount(
                m_native,
                arguments,
                desc.offset,
                count,
                desc.count_offset,
                desc.draw_count,
                stride
            );
        } else {
            m_table.vkCmdDrawIndexedIndirect(m_native, arguments, desc.offset, desc.draw_count, stride);
        }
    }

    void VulkanCommandBuffer::draw_mesh(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept {
        if (can_record(m_checker.draw_mesh(group_count_x, group_count_y, group_count_z))) {
            m_table.vkCmdDrawMeshTasksEXT(m_native, group_count_x, group_count_y, group_count_z);
        }
    }

    void VulkanCommandBuffer::draw_mesh_indirect(const rhi::IndirectDrawDesc& desc) noexcept {
        if (!can_record(m_checker.draw_mesh_indirect(desc))) {
            return;
        }

        const VkBuffer arguments = m_device.get(desc.arguments).handle;
        const u32      stride    = desc.stride == 0 ? u32{sizeof(rhi::DispatchArguments)} : desc.stride;
        if (desc.count) {
            const VkBuffer count = m_device.get(desc.count).handle;
            m_table.vkCmdDrawMeshTasksIndirectCountEXT(
                m_native,
                arguments,
                desc.offset,
                count,
                desc.count_offset,
                desc.draw_count,
                stride
            );
        } else {
            m_table.vkCmdDrawMeshTasksIndirectEXT(m_native, arguments, desc.offset, desc.draw_count, stride);
        }
    }

    void VulkanCommandBuffer::dispatch(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept {
        if (can_record(m_checker.dispatch(group_count_x, group_count_y, group_count_z))) {
            m_table.vkCmdDispatch(m_native, group_count_x, group_count_y, group_count_z);
        }
    }

    void VulkanCommandBuffer::dispatch_indirect(rhi::BufferHandle arguments, u64 offset) noexcept {
        if (can_record(m_checker.dispatch_indirect(arguments, offset))) {
            m_table.vkCmdDispatchIndirect(m_native, m_device.get(arguments).handle, offset);
        }
    }

    void VulkanCommandBuffer::copy_buffer(const rhi::BufferCopy& copy) noexcept {
        if (can_record(m_checker.copy_buffer(copy))) {
            const VkBufferCopy region{copy.source_offset, copy.destination_offset, copy.size};
            const VkBuffer     source      = m_device.get(copy.source).handle;
            const VkBuffer     destination = get_written_buffer(copy.destination);
            m_table.vkCmdCopyBuffer(m_native, source, destination, 1, &region);
        }
    }

    void VulkanCommandBuffer::copy_buffer_to_texture(const rhi::BufferTextureCopy& copy) noexcept {
        if (can_record(m_checker.copy_buffer_to_texture(copy))) {
            const VulkanTexture&    texture = m_device.get(copy.region.texture);
            const VkBufferImageCopy region  = to_vulkan(copy, texture.desc);
            m_table.vkCmdCopyBufferToImage(
                m_native,
                m_device.get(copy.buffer).handle,
                texture.handle,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1,
                &region
            );
        }
    }

    void VulkanCommandBuffer::copy_texture_to_buffer(const rhi::BufferTextureCopy& copy) noexcept {
        if (can_record(m_checker.copy_texture_to_buffer(copy))) {
            const VulkanTexture&    texture = m_device.get(copy.region.texture);
            const VkBufferImageCopy region  = to_vulkan(copy, texture.desc);
            m_table.vkCmdCopyImageToBuffer(
                m_native,
                texture.handle,
                texture.read_layout,
                get_written_buffer(copy.buffer),
                1,
                &region
            );
        }
    }

    void VulkanCommandBuffer::copy_texture(const rhi::TextureCopy& copy) noexcept {
        if (!can_record(m_checker.copy_texture(copy))) {
            return;
        }

        const rhi::TextureRegion& region      = copy.source;
        const VulkanTexture&      source      = m_device.get(region.texture);
        const VulkanTexture&      destination = m_device.get(copy.destination);
        const VkImageAspectFlags  aspects     = get_aspects(source.desc.format);
        const rhi::Extent3D       extent      = get_extent(region, source.desc);
        const VkImageCopy         native{
            .srcSubresource = {aspects, region.mip, region.base_layer, region.layer_count},
            .srcOffset      = to_vulkan(region.offset),
            .dstSubresource = {aspects, copy.destination_mip, copy.destination_base_layer, region.layer_count},
            .dstOffset      = to_vulkan(copy.destination_offset),
            .extent         = {extent.width, extent.height, extent.depth},
        };
        m_table.vkCmdCopyImage(
            m_native,
            source.handle,
            source.read_layout,
            destination.handle,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &native
        );
    }

    void VulkanCommandBuffer::fill_buffer(rhi::BufferHandle buffer, u64 offset, u64 size, u32 value) noexcept {
        if (can_record(m_checker.fill_buffer(buffer, offset, size))) {
            m_table.vkCmdFillBuffer(m_native, get_written_buffer(buffer), offset, size, value);
        }
    }

    void VulkanCommandBuffer::begin_region(StringView name) noexcept {
        if (can_record(m_checker.begin_region())) {
            m_context.begin_label(m_native, name);
            m_device.get_profiler().begin_region(m_native, get_queue(), m_regions, name);
        }
    }

    void VulkanCommandBuffer::end_region() noexcept {
        if (can_record(m_checker.end_region())) {
            m_device.get_profiler().end_region(m_native, m_regions);
            m_context.end_label(m_native);
        }
    }

    VkBuffer VulkanCommandBuffer::get_written_buffer(rhi::BufferHandle buffer) noexcept {
        const VulkanBuffer& state = m_device.get(buffer);
        m_writes_readback         = m_writes_readback || state.memory == rhi::MemoryKind::Readback;
        return state.handle;
    }

    void VulkanCommandBuffer::make_visible_to_host() noexcept {
        VkMemoryBarrier2 barrier{};
        barrier.sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        barrier.srcStageMask  = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstStageMask  = VK_PIPELINE_STAGE_2_HOST_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo info{};
        info.sType              = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        info.memoryBarrierCount = 1;
        info.pMemoryBarriers    = &barrier;
        m_table.vkCmdPipelineBarrier2(m_native, &info);
    }

    void VulkanCommandBuffer::set_pipeline(const VulkanPipeline& pipeline, VkPipelineBindPoint bind_point) noexcept {
        m_layout     = pipeline.layout;
        m_bind_point = bind_point;
        m_table.vkCmdBindPipeline(m_native, bind_point, pipeline.handle);
    }

} // namespace wmoge::rhi_vulkan
