// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_binding_internal.hpp"

#include "vulkan_conversion_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::rhi_vulkan {

    namespace {

        constexpr u32 TEXTURE_BINDING = 0;
        constexpr u32 SAMPLER_BINDING = 1;

        constexpr u32 FALLBACK_SIZE     = 8;
        constexpr u32 FALLBACK_COLORS[] = {0xFFFF00FFu, 0xFF000000u}; // Magenta and black.

        /** @brief Every pipeline declares the same range, so changing the pipeline never disturbs bound sets. */
        constexpr VkPushConstantRange ROOT_CONSTANTS{
            .stageFlags = VK_SHADER_STAGE_ALL,
            .offset     = 0,
            .size       = rhi::MAX_ROOT_CONSTANT_SIZE,
        };

        template<typename T>
        Status reserve_next(Array<T>& array, AllocationMeta meta) noexcept {
            return array.full() ? array.try_reserve(array.capacity() * 2 + 16, meta) : Status{};
        }

    } // namespace

    Status VulkanBindlessTables::initialize(const rhi::ResourceLimits& limits) noexcept {
        const AllocationMeta meta = WG_ALLOC_META("vulkan bindless tables");
        WG_TRY(m_textures.try_reserve(limits.sampled_textures, meta));
        WG_TRY(m_samplers.try_reserve(limits.samplers, meta));
        WG_TRY(create_set(limits));
        WG_TRY(create_fallback_texture());
        WG_TRY(create_fallback_sampler());
        write_texture(0, m_fallback_view, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
        write_sampler(0, m_fallback_sampler);
        return StatusCode::Ok;
    }

    void VulkanBindlessTables::shutdown() noexcept {
        const VolkDeviceTable& vk     = m_context.get_table();
        const VkDevice         device = m_context.get_device();
        if (device == VK_NULL_HANDLE) {
            return;
        }

        vk.vkDestroySampler(device, m_fallback_sampler, m_context.get_callbacks());
        vk.vkDestroyImageView(device, m_fallback_view, m_context.get_callbacks());
        if (m_fallback_image != VK_NULL_HANDLE) {
            vmaDestroyImage(m_context.get_memory(), m_fallback_image, m_fallback_allocation);
        }

        vk.vkDestroyDescriptorPool(device, m_pool, m_context.get_callbacks());
        vk.vkDestroyDescriptorSetLayout(device, m_layout, m_context.get_callbacks());
        m_fallback_sampler = VK_NULL_HANDLE;
        m_fallback_view    = VK_NULL_HANDLE;
        m_fallback_image   = VK_NULL_HANDLE;
        m_pool             = VK_NULL_HANDLE;
        m_layout           = VK_NULL_HANDLE;
    }

    u32 VulkanBindlessTables::add_texture(VkImageView view, VkImageLayout layout) noexcept {
        const u32 index = m_textures.acquire();
        write_texture(index, view, layout);
        return index;
    }

    u32 VulkanBindlessTables::add_sampler(VkSampler sampler) noexcept {
        const u32 index = m_samplers.acquire();
        write_sampler(index, sampler);
        return index;
    }

    void VulkanBindlessTables::remove_texture(u32 index) noexcept {
        if (index != 0) {
            write_texture(index, m_fallback_view, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
            m_textures.release(index);
        }
    }

    void VulkanBindlessTables::remove_sampler(u32 index) noexcept {
        if (index != 0) {
            write_sampler(index, m_fallback_sampler);
            m_samplers.release(index);
        }
    }

    Status VulkanBindlessTables::create_set(const rhi::ResourceLimits& limits) noexcept {
        const VolkDeviceTable&             vk         = m_context.get_table();
        const VkDevice                     device     = m_context.get_device();
        const VkDescriptorSetLayoutBinding bindings[] = {
            {TEXTURE_BINDING, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, limits.sampled_textures, VK_SHADER_STAGE_ALL, nullptr},
            {SAMPLER_BINDING, VK_DESCRIPTOR_TYPE_SAMPLER, limits.samplers, VK_SHADER_STAGE_ALL, nullptr},
        };
        constexpr VkDescriptorBindingFlags FLAGS           = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT
                                                             | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT
                                                             | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
        constexpr VkDescriptorBindingFlags BINDING_FLAGS[] = {FLAGS, FLAGS};
        const VkDescriptorSetLayoutBindingFlagsCreateInfo flags_info{
            .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
            .pNext         = nullptr,
            .bindingCount  = 2,
            .pBindingFlags = BINDING_FLAGS,
        };
        const VkDescriptorSetLayoutCreateInfo layout_info{
            .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .pNext        = &flags_info,
            .flags        = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
            .bindingCount = 2,
            .pBindings    = bindings,
        };
        WG_TRY(m_context.check(
            vk.vkCreateDescriptorSetLayout(device, &layout_info, m_context.get_callbacks(), &m_layout),
            "create the bindless layout"
        ));

        const VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, limits.sampled_textures},
            {VK_DESCRIPTOR_TYPE_SAMPLER, limits.samplers},
        };
        const VkDescriptorPoolCreateInfo pool_info{
            .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
            .pNext         = nullptr,
            .flags         = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
            .maxSets       = 1,
            .poolSizeCount = 2,
            .pPoolSizes    = sizes,
        };
        WG_TRY(m_context.check(
            vk.vkCreateDescriptorPool(device, &pool_info, m_context.get_callbacks(), &m_pool),
            "create the bindless pool"
        ));

        const VkDescriptorSetAllocateInfo set_info{
            .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .pNext              = nullptr,
            .descriptorPool     = m_pool,
            .descriptorSetCount = 1,
            .pSetLayouts        = &m_layout,
        };
        WG_TRY(m_context.check(vk.vkAllocateDescriptorSets(device, &set_info, &m_set), "allocate the bindless set"));
        m_context.set_name(VK_OBJECT_TYPE_DESCRIPTOR_SET, to_object(m_set), "bindless tables");
        return StatusCode::Ok;
    }

    Status VulkanBindlessTables::create_fallback_texture() noexcept {
        VkImageCreateInfo image_info{};
        image_info.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image_info.imageType     = VK_IMAGE_TYPE_2D;
        image_info.format        = VK_FORMAT_R8G8B8A8_UNORM;
        image_info.extent        = {FALLBACK_SIZE, FALLBACK_SIZE, 1};
        image_info.mipLevels     = 1;
        image_info.arrayLayers   = 1;
        image_info.samples       = VK_SAMPLE_COUNT_1_BIT;
        image_info.tiling        = VK_IMAGE_TILING_OPTIMAL;
        image_info.usage         = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        VmaAllocationCreateInfo memory_info{};
        memory_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        WG_TRY(m_context.check(
            vmaCreateImage(
                m_context.get_memory(),
                &image_info,
                &memory_info,
                &m_fallback_image,
                &m_fallback_allocation,
                nullptr
            ),
            "create the fallback texture"
        ));
        m_context.set_name(VK_OBJECT_TYPE_IMAGE, to_object(m_fallback_image), "missing texture");
        WG_TRY(fill_fallback_texture());

        VkImageViewCreateInfo view_info{};
        view_info.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image            = m_fallback_image;
        view_info.viewType         = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format           = image_info.format;
        view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        return m_context.check(
            m_context.get_table()
                .vkCreateImageView(m_context.get_device(), &view_info, m_context.get_callbacks(), &m_fallback_view),
            "create the fallback view"
        );
    }

    Status VulkanBindlessTables::fill_fallback_texture() noexcept {
        VkBufferCreateInfo buffer_info{};
        buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer_info.size  = sizeof(u32) * FALLBACK_SIZE * FALLBACK_SIZE;
        buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        VmaAllocationCreateInfo memory_info{};
        memory_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        memory_info.usage = VMA_MEMORY_USAGE_AUTO;
        memory_info.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

        VkBuffer          buffer     = VK_NULL_HANDLE;
        VmaAllocation     allocation = VK_NULL_HANDLE;
        VmaAllocationInfo allocated{};
        WG_TRY(m_context.check(
            vmaCreateBuffer(m_context.get_memory(), &buffer_info, &memory_info, &buffer, &allocation, &allocated),
            "create the fallback staging buffer"
        ));
        for (u32 i = 0; i < FALLBACK_SIZE * FALLBACK_SIZE; ++i) {
            const u32 color = FALLBACK_COLORS[(i / 2 + i / FALLBACK_SIZE / 2) % 2];
            std::memcpy(static_cast<byte*>(allocated.pMappedData) + i * sizeof(u32), &color, sizeof(u32));
        }

        const Status status = m_context.run_commands(rhi::QueueType::Graphics, [&](VkCommandBuffer command_buffer) {
            const VolkDeviceTable& vk = m_context.get_table();
            VkImageMemoryBarrier2  barrier{};
            barrier.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            barrier.dstStageMask        = VK_PIPELINE_STAGE_2_COPY_BIT;
            barrier.dstAccessMask       = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            barrier.newLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image               = m_fallback_image;
            barrier.subresourceRange    = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            VkDependencyInfo dependency{};
            dependency.sType                   = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers    = &barrier;
            vk.vkCmdPipelineBarrier2(command_buffer, &dependency);

            VkBufferImageCopy region{};
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageExtent      = {FALLBACK_SIZE, FALLBACK_SIZE, 1};
            vk.vkCmdCopyBufferToImage(
                command_buffer,
                buffer,
                m_fallback_image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1,
                &region
            );

            barrier.srcStageMask  = barrier.dstStageMask;
            barrier.srcAccessMask = barrier.dstAccessMask;
            barrier.dstStageMask  = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            barrier.oldLayout     = barrier.newLayout;
            barrier.newLayout     = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
            vk.vkCmdPipelineBarrier2(command_buffer, &dependency);
        });
        vmaDestroyBuffer(m_context.get_memory(), buffer, allocation);
        return status;
    }

    Status VulkanBindlessTables::create_fallback_sampler() noexcept {
        VkSamplerCreateInfo info{};
        info.sType      = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter  = VK_FILTER_LINEAR;
        info.minFilter  = VK_FILTER_LINEAR;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.maxLod     = VK_LOD_CLAMP_NONE;
        return m_context.check(
            m_context.get_table()
                .vkCreateSampler(m_context.get_device(), &info, m_context.get_callbacks(), &m_fallback_sampler),
            "create the fallback sampler"
        );
    }

    void VulkanBindlessTables::write_texture(u32 index, VkImageView view, VkImageLayout layout) noexcept {
        const VkDescriptorImageInfo image{VK_NULL_HANDLE, view, layout};
        VkWriteDescriptorSet        write{};
        write.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet          = m_set;
        write.dstBinding      = TEXTURE_BINDING;
        write.dstArrayElement = index;
        write.descriptorCount = 1;
        write.descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        write.pImageInfo      = &image;
        m_context.get_table().vkUpdateDescriptorSets(m_context.get_device(), 1, &write, 0, nullptr);
    }

    void VulkanBindlessTables::write_sampler(u32 index, VkSampler sampler) noexcept {
        const VkDescriptorImageInfo image{sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet        write{};
        write.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet          = m_set;
        write.dstBinding      = SAMPLER_BINDING;
        write.dstArrayElement = index;
        write.descriptorCount = 1;
        write.descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLER;
        write.pImageInfo      = &image;
        m_context.get_table().vkUpdateDescriptorSets(m_context.get_device(), 1, &write, 0, nullptr);
    }

    Status VulkanLayoutCache::initialize(VkDescriptorSetLayout bindless_layout) noexcept {
        m_bindless_layout                 = bindless_layout;
        const Result<NativeLayout> layout = get_layout({});
        WG_TRY(layout.status());
        m_base_layout = layout.value().pipeline;
        return StatusCode::Ok;
    }

    void VulkanLayoutCache::shutdown() noexcept {
        const VolkDeviceTable& vk = m_context.get_table();
        for (const NativeLayout& layout : m_pipeline_layouts) {
            vk.vkDestroyPipelineLayout(m_context.get_device(), layout.pipeline, m_context.get_callbacks());
        }

        for (const SetEntry& entry : m_set_layouts) {
            vk.vkDestroyDescriptorSetLayout(m_context.get_device(), entry.handle, m_context.get_callbacks());
        }

        m_pipeline_layouts.release();
        m_set_layouts.release();
        m_base_layout = VK_NULL_HANDLE;
    }

    Result<NativeLayout> VulkanLayoutCache::get_layout(const rhi::backend::PipelineLayout& layout) noexcept {
        const std::lock_guard lock(m_mutex);
        NativeLayout          result;
        for (u32 set = 0; set < rhi::RESOURCE_SET_COUNT; ++set) {
            const Result<VkDescriptorSetLayout> handle = get_set_layout(layout.sets[set]);
            if (!handle) {
                return handle.status();
            }

            result.sets[set] = handle.value();
        }

        const auto* const found = std::ranges::find(m_pipeline_layouts, result.sets, &NativeLayout::sets);
        if (found != m_pipeline_layouts.end()) {
            return *found;
        }

        if (const Status status = reserve_next(m_pipeline_layouts, WG_ALLOC_META("vulkan layouts")); !status) {
            return status;
        }

        const VkDescriptorSetLayout      sets[] = {m_bindless_layout, result.sets[0], result.sets[1]};
        const VkPipelineLayoutCreateInfo info{
            .sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .pNext                  = nullptr,
            .flags                  = 0,
            .setLayoutCount         = 1 + rhi::RESOURCE_SET_COUNT,
            .pSetLayouts            = sets,
            .pushConstantRangeCount = 1,
            .pPushConstantRanges    = &ROOT_CONSTANTS,
        };
        const Status status = m_context.check(
            m_context.get_table()
                .vkCreatePipelineLayout(m_context.get_device(), &info, m_context.get_callbacks(), &result.pipeline),
            "create a pipeline layout"
        );
        if (!status) {
            return status;
        }

        return m_pipeline_layouts.push_back(result);
    }

    Result<VkDescriptorSetLayout> VulkanLayoutCache::get_set_layout(const rhi::backend::SetLayout& layout) noexcept {
        const auto* const found = std::ranges::find(m_set_layouts, layout, &SetEntry::key);
        if (found != m_set_layouts.end()) {
            return found->handle;
        }

        if (const Status status = reserve_next(m_set_layouts, WG_ALLOC_META("vulkan layouts")); !status) {
            return status;
        }

        FixedArray<VkDescriptorSetLayoutBinding, rhi::MAX_BINDINGS> bindings;
        for (u32 slot = 0; slot < rhi::MAX_BINDINGS; ++slot) {
            if ((layout.slots & (1u << slot)) != 0) {
                bindings.push_back({slot, to_vulkan(layout.types[slot]), 1, VK_SHADER_STAGE_ALL, nullptr});
            }
        }

        const VkDescriptorSetLayoutCreateInfo info{
            .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .pNext        = nullptr,
            .flags        = 0,
            .bindingCount = static_cast<u32>(bindings.size()),
            .pBindings    = bindings.data(),
        };
        SetEntry     entry{.key = layout};
        const Status status = m_context.check(
            m_context.get_table()
                .vkCreateDescriptorSetLayout(m_context.get_device(), &info, m_context.get_callbacks(), &entry.handle),
            "create a descriptor set layout"
        );
        if (!status) {
            return status;
        }

        return m_set_layouts.push_back(entry).handle;
    }

    void VulkanSetAllocator::shutdown() noexcept {
        for (const VkDescriptorPool pool : m_pools) {
            m_context.get_table().vkDestroyDescriptorPool(m_context.get_device(), pool, m_context.get_callbacks());
        }

        m_pools.clear();
    }

    void VulkanSetAllocator::reset() noexcept {
        if (!m_is_used) {
            return;
        }

        for (usize i = 0; i <= m_current; ++i) {
            m_context.get_table().vkResetDescriptorPool(m_context.get_device(), m_pools[i], 0);
        }

        m_current = 0;
        m_is_used = false;
    }

    Result<VkDescriptorSet> VulkanSetAllocator::allocate(VkDescriptorSetLayout layout) noexcept {
        m_is_used = true;
        for (;;) {
            const VkDescriptorSetAllocateInfo info{
                .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                .pNext              = nullptr,
                .descriptorPool     = m_pools[m_current],
                .descriptorSetCount = 1,
                .pSetLayouts        = &layout,
            };
            VkDescriptorSet set   = VK_NULL_HANDLE;
            const VkResult result = m_context.get_table().vkAllocateDescriptorSets(m_context.get_device(), &info, &set);
            if (result == VK_SUCCESS) {
                return set;
            }

            if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL) {
                return m_context.check(result, "allocate a descriptor set");
            }

            if (m_current + 1 == m_pools.size()) {
                if (const Status status = add_pool(); !status) {
                    return status;
                }
            }

            ++m_current;
        }
    }

    Status VulkanSetAllocator::add_pool() noexcept {
        if (m_pools.full()) {
            return StatusCode::OutOfCapacity;
        }

        const u32                  sets    = FIRST_SETS << m_pools.size();
        const VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, sets * 6},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, sets * 4},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sets * 2},
            {VK_DESCRIPTOR_TYPE_SAMPLER, sets * 2},
        };
        const VkDescriptorPoolCreateInfo info{
            .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
            .pNext         = nullptr,
            .flags         = 0,
            .maxSets       = sets,
            .poolSizeCount = 4,
            .pPoolSizes    = sizes,
        };
        VkDescriptorPool pool = VK_NULL_HANDLE;
        WG_TRY(m_context.check(
            m_context.get_table()
                .vkCreateDescriptorPool(m_context.get_device(), &info, m_context.get_callbacks(), &pool),
            "create a descriptor pool"
        ));
        m_pools.push_back(pool);
        return StatusCode::Ok;
    }

} // namespace wmoge::rhi_vulkan
