// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_context_internal.hpp"
#include "vulkan_native_internal.hpp"
#include "vulkan_resources_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/backend/index_table.hpp>
#include <wmoge/rhi/backend/pipeline_layout.hpp>
#include <wmoge/rhi/device.hpp>

#include <mutex>

namespace wmoge::rhi_vulkan {

    /** @brief Set 0 with every sampled texture and sampler. Its owner synchronizes all calls. */
    class VulkanBindlessTables {
    public:
        VulkanBindlessTables(VulkanContext& context, Allocator& allocator) noexcept
            : m_context(context),
              m_textures(allocator),
              m_samplers(allocator) {}

        Status initialize(const rhi::ResourceLimits& limits) noexcept;
        void shutdown() noexcept;

        [[nodiscard]] VkDescriptorSetLayout get_layout() const noexcept { return m_layout; }
        [[nodiscard]] VkDescriptorSet get_set() const noexcept { return m_set; }
        [[nodiscard]] u32 get_texture_count() const noexcept { return m_textures.get_size(); }
        [[nodiscard]] u32 get_sampler_count() const noexcept { return m_samplers.get_size(); }
        [[nodiscard]] bool has_texture_space() const noexcept { return m_textures.has_space(); }
        [[nodiscard]] bool has_sampler_space() const noexcept { return m_samplers.has_space(); }

        /** @brief Requires a free slot. */
        [[nodiscard]] u32 add_texture(VkImageView view, VkImageLayout layout) noexcept;
        [[nodiscard]] u32 add_sampler(VkSampler sampler) noexcept;

        /** @brief Point the slot to the fallback and allow its reuse. Zero stands for a resource without a slot. */
        void remove_texture(u32 index) noexcept;
        void remove_sampler(u32 index) noexcept;

    private:
        Status create_set(const rhi::ResourceLimits& limits) noexcept;
        Status create_fallback_texture() noexcept;
        Status create_fallback_sampler() noexcept;
        Status fill_fallback_texture() noexcept;
        void write_texture(u32 index, VkImageView view, VkImageLayout layout) noexcept;
        void write_sampler(u32 index, VkSampler sampler) noexcept;

    private:
        VulkanContext&           m_context;
        rhi::backend::IndexTable m_textures;
        rhi::backend::IndexTable m_samplers;
        VkDescriptorSetLayout    m_layout              = VK_NULL_HANDLE;
        VkDescriptorPool         m_pool                = VK_NULL_HANDLE;
        VkDescriptorSet          m_set                 = VK_NULL_HANDLE;
        VkImage                  m_fallback_image      = VK_NULL_HANDLE;
        VmaAllocation            m_fallback_allocation = VK_NULL_HANDLE;
        VkImageView              m_fallback_view       = VK_NULL_HANDLE;
        VkSampler                m_fallback_sampler    = VK_NULL_HANDLE;
    };

    /** @brief Descriptor set and pipeline layouts, shared by all pipelines that declare the same bindings. */
    class VulkanLayoutCache {
    public:
        VulkanLayoutCache(VulkanContext& context, Allocator& allocator) noexcept
            : m_context(context),
              m_set_layouts(allocator),
              m_pipeline_layouts(allocator) {}

        Status initialize(VkDescriptorSetLayout bindless_layout) noexcept;
        void shutdown() noexcept;

        /** @brief Layout without own bindings. It suits set 0 of every pipeline. */
        [[nodiscard]] VkPipelineLayout get_base_layout() const noexcept { return m_base_layout; }

        /** @brief Any thread. */
        [[nodiscard]] Result<NativeLayout> get_layout(const rhi::backend::PipelineLayout& layout) noexcept;

    private:
        struct SetEntry {
            rhi::backend::SetLayout key;
            VkDescriptorSetLayout   handle = VK_NULL_HANDLE;
        };

        Result<VkDescriptorSetLayout> get_set_layout(const rhi::backend::SetLayout& layout) noexcept;

    private:
        VulkanContext&        m_context;
        std::mutex            m_mutex;
        VkDescriptorSetLayout m_bindless_layout = VK_NULL_HANDLE;
        VkPipelineLayout      m_base_layout     = VK_NULL_HANDLE;
        Array<SetEntry>       m_set_layouts;
        Array<NativeLayout>   m_pipeline_layouts;
    };

    /** @brief Temporary sets of one recording slot and frame. Further pools are added on demand and then kept. */
    class VulkanSetAllocator {
    public:
        explicit VulkanSetAllocator(VulkanContext& context) noexcept
            : m_context(context) {}

        Status initialize() noexcept { return add_pool(); }
        void shutdown() noexcept;

        /** @brief Requires that the GPU has finished with all sets. */
        void reset() noexcept;
        [[nodiscard]] Result<VkDescriptorSet> allocate(VkDescriptorSetLayout layout) noexcept;

    private:
        static constexpr usize MAX_POOLS  = 8;
        static constexpr u32   FIRST_SETS = 64; ///< Doubled with each further pool.

        Status add_pool() noexcept;

    private:
        VulkanContext&                          m_context;
        FixedArray<VkDescriptorPool, MAX_POOLS> m_pools;
        usize                                   m_current = 0;
        bool                                    m_is_used = false;
    };

} // namespace wmoge::rhi_vulkan
