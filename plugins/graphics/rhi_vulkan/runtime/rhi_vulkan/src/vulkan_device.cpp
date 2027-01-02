// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_device_internal.hpp"

#include "vulkan_conversion_internal.hpp"
#include "vulkan_log_internal.hpp"
#include "vulkan_surface_internal.hpp"

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/rhi/validation.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>

namespace wmoge::rhi_vulkan {

    namespace {

        constexpr u32  SPIRV_MAGIC      = 0x0723'0203;
        constexpr u64  NO_TIMEOUT       = std::numeric_limits<u64>::max();
        constexpr auto FRAME_DATA_USAGE = rhi::BufferUsage::ShaderRead | rhi::BufferUsage::Index
                                          | rhi::BufferUsage::IndirectArguments | rhi::BufferUsage::CopySource;

        /** @brief Work that touches an acquired image waits for it in these stages. */
        constexpr VkPipelineStageFlags2 SWAPCHAIN_STAGES =
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;

        [[nodiscard]] VkBufferCreateInfo make_buffer_info(const rhi::BufferDesc& desc) noexcept {
            VkBufferCreateInfo info{};
            info.sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            info.size        = desc.size;
            info.usage       = to_vulkan(desc.usage);
            info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            return info;
        }

        [[nodiscard]] VkImageCreateInfo make_image_info(const rhi::TextureDesc& desc) noexcept {
            const bool        is_cube = desc.type == rhi::TextureType::Cube;
            const bool        is_3d   = desc.type == rhi::TextureType::Texture3D;
            VkImageCreateInfo info{};
            info.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
            info.flags         = is_cube ? VkImageCreateFlags{VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT} : 0;
            info.imageType     = is_3d ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
            info.format        = to_vulkan(desc.format);
            info.extent        = {desc.extent.width, desc.extent.height, desc.extent.depth};
            info.mipLevels     = desc.mip_count;
            info.arrayLayers   = desc.layer_count;
            info.samples       = VK_SAMPLE_COUNT_1_BIT;
            info.tiling        = VK_IMAGE_TILING_OPTIMAL;
            info.usage         = to_vulkan(desc.usage);
            info.sharingMode   = VK_SHARING_MODE_EXCLUSIVE;
            info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            return info;
        }

        [[nodiscard]] VmaAllocationCreateInfo make_memory_info(rhi::MemoryKind memory) noexcept {
            VmaAllocationCreateInfo info{};
            info.usage = VMA_MEMORY_USAGE_AUTO;
            info.flags = VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT;
            switch (memory) {
                case rhi::MemoryKind::Upload:
                    info.flags |=
                        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
                    info.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
                    break;
                case rhi::MemoryKind::Readback:
                    info.flags |= VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
                    info.requiredFlags  = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
                    info.preferredFlags = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
                    break;
                default:
                    info.usage         = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
                    info.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
                    break;
            }

            return info;
        }

        /** @brief Copies need their own layout, and only the general one also suits sampling and depth tests. */
        [[nodiscard]] VkImageLayout select_read_layout(Flags<rhi::TextureUsage> usage) noexcept {
            if (!usage.has(rhi::TextureUsage::CopySource)) {
                return VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
            }

            return usage.has_any(rhi::TextureUsage::Sampled | rhi::TextureUsage::DepthStencil)
                       ? VK_IMAGE_LAYOUT_GENERAL
                       : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        }

        [[nodiscard]] VkImageViewType get_sampled_type(rhi::TextureType type, u32 layer_count) noexcept {
            switch (type) {
                case rhi::TextureType::Texture3D:
                    return VK_IMAGE_VIEW_TYPE_3D;
                case rhi::TextureType::Cube:
                    return layer_count > 6 ? VK_IMAGE_VIEW_TYPE_CUBE_ARRAY : VK_IMAGE_VIEW_TYPE_CUBE;
                default:
                    return layer_count > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
            }
        }

        [[nodiscard]] VkStencilOpState
        to_native_face(const rhi::StencilFaceState& face, const rhi::DepthStencilState& state) noexcept {
            return {
                .failOp      = to_vulkan(face.fail),
                .passOp      = to_vulkan(face.pass),
                .depthFailOp = to_vulkan(face.depth_fail),
                .compareOp   = to_vulkan(face.compare),
                .compareMask = state.stencil_read_mask,
                .writeMask   = state.stencil_write_mask,
                .reference   = state.stencil_reference,
            };
        }

        [[nodiscard]] VkPipelineColorBlendAttachmentState to_native_blend(const rhi::ColorTargetDesc& target) noexcept {
            const rhi::BlendState& blend = target.blend;
            return {
                .blendEnable         = blend.is_enabled ? VK_TRUE : VK_FALSE,
                .srcColorBlendFactor = to_vulkan(blend.source_color),
                .dstColorBlendFactor = to_vulkan(blend.destination_color),
                .colorBlendOp        = to_vulkan(blend.color_op),
                .srcAlphaBlendFactor = to_vulkan(blend.source_alpha),
                .dstAlphaBlendFactor = to_vulkan(blend.destination_alpha),
                .alphaBlendOp        = to_vulkan(blend.alpha_op),
                .colorWriteMask      = target.write_mask.bits(), // Both use the same bits.
            };
        }

        [[nodiscard]] VkPipelineShaderStageCreateInfo to_native_stage(const VulkanShader& shader) noexcept {
            VkPipelineShaderStageCreateInfo info{};
            info.sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            info.stage  = to_vulkan(shader.stage);
            info.module = shader.handle;
            info.pName  = shader.entry_point.c_str();
            return info;
        }

        [[nodiscard]] VkSemaphoreSubmitInfo
        make_semaphore_info(VkSemaphore semaphore, u64 value, VkPipelineStageFlags2 stages) noexcept {
            VkSemaphoreSubmitInfo info{};
            info.sType     = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            info.semaphore = semaphore;
            info.value     = value;
            info.stageMask = stages;
            return info;
        }

        template<typename Pool>
        void report_leaks_in(const Pool& pool, [[maybe_unused]] StringView type) noexcept {
            pool.for_each([&](auto, [[maybe_unused]] const auto& resource) {
                WG_LOG_WARNING(LOG_RHI_VULKAN, "Leaked {} '{}'", type, resource.name.view());
            });
        }

    } // namespace

    VulkanDevice::VulkanDevice(MemoryDomainId memory_domain) noexcept
        : m_allocator(memory_domain),
          m_command_infos(m_allocator),
          m_wait_infos(m_allocator),
          m_signal_infos(m_allocator),
          m_present_semaphores(m_allocator),
          m_present_swapchains(m_allocator),
          m_present_indices(m_allocator),
          m_present_results(m_allocator),
          m_presented(m_allocator),
          m_buffers(m_allocator),
          m_textures(m_allocator),
          m_views(m_allocator),
          m_samplers(m_allocator),
          m_shaders(m_allocator),
          m_graphics_pipelines(m_allocator),
          m_compute_pipelines(m_allocator),
          m_swapchains(m_allocator),
          m_retired_buffers(m_allocator),
          m_retired_textures(m_allocator),
          m_retired_views(m_allocator),
          m_retired_samplers(m_allocator),
          m_retired_graphics_pipelines(m_allocator),
          m_retired_compute_pipelines(m_allocator),
          m_notifications(m_allocator),
          m_publishing(m_allocator),
          m_command_pools(m_allocator),
          m_native_buffers(m_allocator),
          m_command_buffers_used(m_allocator) {}

    VulkanDevice::~VulkanDevice() {
        shutdown();
    }

    Status VulkanDevice::initialize(const rhi::DeviceDesc& desc) noexcept {
        WG_PROFILE_SCOPE("initialize vulkan device");
        WG_VERIFY(!m_is_initialized, "The device is already initialized");
        WG_TRY(rhi::validate(desc));
        m_is_initialized     = true;
        m_main_thread        = std::this_thread::get_id();
        m_needs_presentation = desc.needs_presentation;
        m_frames_in_flight   = desc.frames_in_flight;

        WG_TRY(m_context.initialize(desc));
        read_format_features();
        m_budget_limit  = desc.memory_budget == 0 ? std::numeric_limits<u64>::max() : desc.memory_budget;
        m_memory_budget = std::min(m_budget_limit, m_context.read_memory_budget(0));

        WG_TRY(initialize_pools(desc));
        WG_TRY(m_bindless.initialize(desc.limits));
        WG_TRY(m_layouts.initialize(m_bindless.get_layout()));
        WG_TRY(m_profiler.initialize(m_frames_in_flight));
        WG_TRY(initialize_pipeline_cache(desc.pipeline_cache));
        WG_TRY(initialize_command_buffers(desc));
        WG_TRY(initialize_frames(desc));

        [[maybe_unused]] const VkPhysicalDeviceProperties& properties = m_context.get_adapter().properties;
        WG_LOG_INFO(
            LOG_RHI_VULKAN,
            "Using '{}' with Vulkan {}.{}.{} and {} MiB of GPU memory",
            get_caps().adapter_name.view(),
            VK_API_VERSION_MAJOR(properties.apiVersion),
            VK_API_VERSION_MINOR(properties.apiVersion),
            VK_API_VERSION_PATCH(properties.apiVersion),
            m_memory_budget / (1024 * 1024)
        );
        return StatusCode::Ok;
    }

    void VulkanDevice::shutdown() noexcept {
        if (!m_is_initialized) {
            return;
        }

        WG_VERIFY(!m_is_in_frame, "End the frame before shutting down the device");
        const VolkDeviceTable&       vk        = m_context.get_table();
        const VkDevice               device    = m_context.get_device();
        const VkAllocationCallbacks* callbacks = m_context.get_callbacks();
        if (device != VK_NULL_HANDLE) {
            static_cast<void>(m_context.check(vk.vkDeviceWaitIdle(device), "wait for the device"));
            publish_notifications();
            if (m_frame_buffer) {
                destroy(m_frame_buffer);
                m_frame_buffer = {};
            }

            {
                const std::lock_guard lock(m_mutex);
                release_retired(std::numeric_limits<u64>::max());
                report_leaks();
                release_resources();
            }

            for (u32 i = 0; i < m_set_allocator_count; ++i) {
                m_set_allocators[i].shutdown();
            }

            for (const VkCommandPool pool : m_command_pools) {
                vk.vkDestroyCommandPool(device, pool, callbacks);
            }

            for (VkSemaphore& timeline : m_timelines) {
                vk.vkDestroySemaphore(device, timeline, callbacks);
                timeline = VK_NULL_HANDLE;
            }

            vk.vkDestroyPipelineCache(device, m_pipeline_cache, callbacks);
            m_pipeline_cache = VK_NULL_HANDLE;
            m_profiler.shutdown();
            m_layouts.shutdown();
            m_bindless.shutdown();
        }

        m_context.shutdown();
        std::destroy_n(m_command_buffers, m_command_buffer_count);
        m_allocator.deallocate(m_command_buffers);
        std::destroy_n(m_set_allocators, m_set_allocator_count);
        m_allocator.deallocate(m_set_allocators);
        m_command_buffers      = nullptr;
        m_command_buffer_count = 0;
        m_set_allocators       = nullptr;
        m_set_allocator_count  = 0;
        m_command_pools.clear();

        m_buffers.release();
        m_textures.release();
        m_views.release();
        m_samplers.release();
        m_shaders.release();
        m_graphics_pipelines.release();
        m_compute_pipelines.release();
        m_swapchains.release();
        m_is_initialized = false;
    }

    bool VulkanDevice::supports_format(rhi::Format format, Flags<rhi::TextureUsage> usage) const noexcept {
        if (!rhi::is_valid_usage(format, usage)
            || (usage.has(rhi::TextureUsage::Writable) && !m_context.get_adapter().has_untyped_images)) {
            return false;
        }

        const VkFormatFeatureFlags required = get_required_features(usage);
        return (m_format_features[static_cast<usize>(format)] & required) == required;
    }

    rhi::MemoryStats VulkanDevice::get_memory_stats() const noexcept {
        const std::lock_guard lock(m_mutex);
        return {.used = m_memory_used, .budget = m_memory_budget};
    }

    rhi::DeviceStats VulkanDevice::get_stats() const noexcept {
        const std::lock_guard lock(m_mutex);
        return m_stats;
    }

    Result<rhi::BufferHandle> VulkanDevice::create_buffer(const rhi::BufferDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = rhi::validate(desc, get_caps()); !status) {
            return status;
        }

        const VkBufferCreateInfo         info = make_buffer_info(desc);
        VkDeviceBufferMemoryRequirements query{};
        query.sType       = VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS;
        query.pCreateInfo = &info;
        VkMemoryRequirements2 requirements{};
        requirements.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
        m_context.get_table().vkGetDeviceBufferMemoryRequirements(m_context.get_device(), &query, &requirements);

        VulkanBuffer buffer{
            .name   = rhi::backend::ResourceName(desc.name),
            .size   = desc.size,
            .charge = requirements.memoryRequirements.size,
            .usage  = desc.usage,
            .memory = desc.memory,
        };
        if (!try_charge(desc.memory, buffer.charge)) {
            return StatusCode::OutOfMemory;
        }

        const VmaAllocationCreateInfo memory_info = make_memory_info(desc.memory);
        VmaAllocationInfo             allocated{};
        const Status                  status = m_context.check(
            vmaCreateBuffer(
                m_context.get_memory(),
                &info,
                &memory_info,
                &buffer.handle,
                &buffer.allocation,
                &allocated
            ),
            "create a buffer"
        );
        if (!status) {
            refund(desc.memory, buffer.charge);
            return status;
        }

        buffer.data = static_cast<byte*>(allocated.pMappedData);
        m_context.set_name(VK_OBJECT_TYPE_BUFFER, to_object(buffer.handle), desc.name.view());
        {
            const std::lock_guard lock(m_mutex);
            if (m_buffers.available() > m_retired_buffers.size()) {
                return m_buffers.emplace(buffer);
            }
        }

        vmaDestroyBuffer(m_context.get_memory(), buffer.handle, buffer.allocation);
        refund(desc.memory, buffer.charge);
        return StatusCode::OutOfCapacity;
    }

    Result<rhi::TextureHandle> VulkanDevice::create_texture(const rhi::TextureDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = rhi::validate(desc, get_caps()); !status) {
            return status;
        }

        VulkanTexture texture;
        if (const Status status = create_native_texture(desc, texture); !status) {
            return status;
        }

        NativeViews views;
        Status      status = create_native_views(texture, desc.type, rhi::resolve({}, desc), desc.name.view(), views);
        if (status) {
            const std::lock_guard lock(m_mutex);
            if (m_textures.available() > m_retired_textures.size() && has_view_space(desc.usage)) {
                return add_texture(texture, views);
            }

            status = StatusCode::OutOfCapacity;
        }

        destroy_native(views);
        vmaDestroyImage(m_context.get_memory(), texture.handle, texture.allocation);
        refund(rhi::MemoryKind::GpuOnly, texture.charge);
        return status;
    }

    Result<rhi::TextureViewHandle> VulkanDevice::create_view(const rhi::TextureViewDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        const VulkanTexture& texture = get(desc.texture);
        if (const Status status = rhi::validate(desc, texture.desc); !status) {
            return status;
        }

        const rhi::TextureRange range = rhi::resolve(desc.range, texture.desc);
        if (desc.type == rhi::TextureType::Cube && range.layer_count > 6 && !m_context.get_adapter().has_cube_arrays) {
            return StatusCode::Unsupported;
        }

        NativeViews views;
        Status      status = create_native_views(texture, desc.type, range, desc.name.view(), views);
        if (status) {
            const std::lock_guard lock(m_mutex);
            if (has_view_space(texture.desc.usage)) {
                return add_view(desc.texture, range, views);
            }

            status = StatusCode::OutOfCapacity;
        }

        destroy_native(views);
        return status;
    }

    Result<rhi::SamplerHandle> VulkanDevice::create_sampler(const rhi::SamplerDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = rhi::validate(desc, get_caps()); !status) {
            return status;
        }

        VkSamplerCreateInfo info{};
        info.sType     = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = to_vulkan(desc.mag_filter);
        info.minFilter = to_vulkan(desc.min_filter);
        info.mipmapMode =
            desc.mip_filter == rhi::Filter::Linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        info.addressModeU     = to_vulkan(desc.address_u);
        info.addressModeV     = to_vulkan(desc.address_v);
        info.addressModeW     = to_vulkan(desc.address_w);
        info.mipLodBias       = desc.mip_bias;
        info.anisotropyEnable = desc.max_anisotropy > 1 ? VK_TRUE : VK_FALSE;
        info.maxAnisotropy    = static_cast<f32>(desc.max_anisotropy);
        info.compareEnable    = desc.enables_compare ? VK_TRUE : VK_FALSE;
        info.compareOp        = to_vulkan(desc.compare);
        info.minLod           = desc.min_mip;
        info.maxLod           = desc.max_mip;
        info.borderColor      = to_vulkan(desc.border_color);

        const VolkDeviceTable& vk = m_context.get_table();
        VulkanSampler          sampler{.name = rhi::backend::ResourceName(desc.name)};
        const Status           status = m_context.check(
            vk.vkCreateSampler(m_context.get_device(), &info, m_context.get_callbacks(), &sampler.handle),
            "create a sampler"
        );
        if (!status) {
            return status;
        }

        m_context.set_name(VK_OBJECT_TYPE_SAMPLER, to_object(sampler.handle), desc.name.view());
        {
            const std::lock_guard lock(m_mutex);
            if (m_samplers.available() > m_retired_samplers.size() && m_bindless.has_sampler_space()) {
                sampler.index = m_bindless.add_sampler(sampler.handle);
                return m_samplers.emplace(sampler);
            }
        }

        vk.vkDestroySampler(m_context.get_device(), sampler.handle, m_context.get_callbacks());
        return StatusCode::OutOfCapacity;
    }

    Result<rhi::ShaderHandle> VulkanDevice::create_shader(const rhi::ShaderDesc& desc) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = rhi::validate(desc); !status) {
            return status;
        }

        if (const Status status = check_shader(desc); !status) {
            return status;
        }

        const Result<VkShaderModule> native = create_shader_module(desc);
        if (!native) {
            return native.status();
        }

        m_context.set_name(VK_OBJECT_TYPE_SHADER_MODULE, to_object(native.value()), desc.name.view());
        {
            const std::lock_guard lock(m_mutex);
            if (!m_shaders.full()) {
                VulkanShader shader{
                    .name   = rhi::backend::ResourceName(desc.name),
                    .stage  = desc.stage,
                    .layout = rhi::backend::make_layout(desc.layout),
                    .handle = native.value(),
                };
                shader.entry_point.assign(desc.entry_point);
                return m_shaders.emplace(shader);
            }
        }

        m_context.get_table().vkDestroyShaderModule(m_context.get_device(), native.value(), m_context.get_callbacks());
        return StatusCode::OutOfCapacity;
    }

    Result<rhi::GraphicsPipelineHandle> VulkanDevice::create_pipeline(const rhi::GraphicsPipelineDesc& desc) noexcept {
        WG_PROFILE_SCOPE("create graphics pipeline");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = rhi::validate(desc); !status) {
            return status;
        }

        if (const Status status = check_pipeline(desc); !status) {
            return status;
        }

        const bool                is_mesh  = !desc.mesh_shader.is_null();
        const VulkanShader&       geometry = m_shaders.get(is_mesh ? desc.mesh_shader : desc.vertex_shader);
        const VulkanShader* const pixel    = desc.pixel_shader ? &m_shaders.get(desc.pixel_shader) : nullptr;

        VulkanPipeline pipeline{
            .name = rhi::backend::ResourceName(desc.name),
            .info = {
                .layout       = geometry.layout,
                .color_count  = static_cast<u32>(desc.color_targets.size()),
                .depth_format = desc.depth_format,
                .writes_depth = desc.depth_stencil.writes_depth,
                .is_mesh      = is_mesh,
            },
        };
        std::ranges::transform(desc.color_targets, pipeline.info.color_formats.begin(), &rhi::ColorTargetDesc::format);
        if (geometry.stage != (is_mesh ? rhi::ShaderStage::Mesh : rhi::ShaderStage::Vertex)
            || (pixel && pixel->stage != rhi::ShaderStage::Pixel)
            || (pixel && !pipeline.info.layout.merge(pixel->layout))) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "Shaders of graphics pipeline '{}' do not fit together", desc.name.view());
            return StatusCode::InvalidArgument;
        }

        const Result<NativeLayout> layout = m_layouts.get_layout(pipeline.info.layout);
        if (!layout) {
            return layout.status();
        }

        pipeline.layout = layout.value();

        FixedArray<VkPipelineShaderStageCreateInfo, 2> stages;
        stages.push_back(to_native_stage(geometry));
        if (pixel) {
            stages.push_back(to_native_stage(*pixel));
        }

        VkPipelineVertexInputStateCreateInfo vertex_input{};
        vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

        VkPipelineInputAssemblyStateCreateInfo input_assembly{};
        input_assembly.sType    = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        input_assembly.topology = to_vulkan(desc.topology);

        VkPipelineViewportStateCreateInfo viewport{};
        viewport.sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport.viewportCount = 1;
        viewport.scissorCount  = 1;

        const rhi::DepthBias&                  bias = desc.depth_bias;
        VkPipelineRasterizationStateCreateInfo rasterization{};
        rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterization.polygonMode =
            desc.fill_mode == rhi::FillMode::Wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
        rasterization.cullMode  = to_vulkan(desc.cull_mode);
        rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterization.depthBiasEnable =
            bias.constant != 0.0f || bias.slope != 0.0f || bias.clamp != 0.0f ? VK_TRUE : VK_FALSE;
        rasterization.depthBiasConstantFactor = bias.constant;
        rasterization.depthBiasClamp          = bias.clamp;
        rasterization.depthBiasSlopeFactor    = bias.slope;
        rasterization.lineWidth               = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisample{};
        multisample.sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        // Vulkan only writes depth while the depth test is enabled.
        const rhi::DepthStencilState&         state = desc.depth_stencil;
        VkPipelineDepthStencilStateCreateInfo depth_stencil{};
        depth_stencil.sType             = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth_stencil.depthTestEnable   = state.tests_depth || state.writes_depth ? VK_TRUE : VK_FALSE;
        depth_stencil.depthWriteEnable  = state.writes_depth ? VK_TRUE : VK_FALSE;
        depth_stencil.depthCompareOp    = state.tests_depth ? to_vulkan(state.depth_compare) : VK_COMPARE_OP_ALWAYS;
        depth_stencil.stencilTestEnable = state.tests_stencil ? VK_TRUE : VK_FALSE;
        depth_stencil.front             = to_native_face(state.front, state);
        depth_stencil.back              = to_native_face(state.back, state);

        FixedArray<VkPipelineColorBlendAttachmentState, rhi::MAX_COLOR_TARGETS> blends;
        FixedArray<VkFormat, rhi::MAX_COLOR_TARGETS>                            formats;
        for (const rhi::ColorTargetDesc& target : desc.color_targets) {
            blends.push_back(to_native_blend(target));
            formats.push_back(to_vulkan(target.format));
        }

        VkPipelineColorBlendStateCreateInfo blend{};
        blend.sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blend.attachmentCount = static_cast<u32>(blends.size());
        blend.pAttachments    = blends.data();

        constexpr VkDynamicState         DYNAMIC_STATES[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{};
        dynamic.sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates    = DYNAMIC_STATES;

        const VkFormat                depth_format = to_vulkan(desc.depth_format);
        const bool                    has_stencil  = rhi::get_format_info(desc.depth_format).has_stencil;
        VkPipelineRenderingCreateInfo rendering{};
        rendering.sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        rendering.colorAttachmentCount    = static_cast<u32>(formats.size());
        rendering.pColorAttachmentFormats = formats.data();
        rendering.depthAttachmentFormat   = depth_format;
        rendering.stencilAttachmentFormat = has_stencil ? depth_format : VK_FORMAT_UNDEFINED;

        VkGraphicsPipelineCreateInfo info{};
        info.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        info.pNext               = &rendering;
        info.stageCount          = static_cast<u32>(stages.size());
        info.pStages             = stages.data();
        info.pVertexInputState   = is_mesh ? nullptr : &vertex_input;
        info.pInputAssemblyState = is_mesh ? nullptr : &input_assembly;
        info.pViewportState      = &viewport;
        info.pRasterizationState = &rasterization;
        info.pMultisampleState   = &multisample;
        info.pDepthStencilState  = &depth_stencil;
        info.pColorBlendState    = &blend;
        info.pDynamicState       = &dynamic;
        info.layout              = pipeline.layout.pipeline;
        info.basePipelineIndex   = -1;

        const VolkDeviceTable& vk     = m_context.get_table();
        const Status           status = m_context.check(
            vk.vkCreateGraphicsPipelines(
                m_context.get_device(),
                m_pipeline_cache,
                1,
                &info,
                m_context.get_callbacks(),
                &pipeline.handle
            ),
            "create a graphics pipeline"
        );
        if (!status) {
            return status;
        }

        m_context.set_name(VK_OBJECT_TYPE_PIPELINE, to_object(pipeline.handle), desc.name.view());
        {
            const std::lock_guard lock(m_mutex);
            if (m_graphics_pipelines.available() > m_retired_graphics_pipelines.size()) {
                return m_graphics_pipelines.emplace(pipeline);
            }
        }

        vk.vkDestroyPipeline(m_context.get_device(), pipeline.handle, m_context.get_callbacks());
        return StatusCode::OutOfCapacity;
    }

    Result<rhi::ComputePipelineHandle> VulkanDevice::create_pipeline(const rhi::ComputePipelineDesc& desc) noexcept {
        WG_PROFILE_SCOPE("create compute pipeline");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        const VulkanShader& shader = m_shaders.get(desc.shader);
        if (shader.stage != rhi::ShaderStage::Compute) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "Compute pipeline '{}' needs a compute shader", desc.name.view());
            return StatusCode::InvalidArgument;
        }

        const Result<NativeLayout> layout = m_layouts.get_layout(shader.layout);
        if (!layout) {
            return layout.status();
        }

        VulkanPipeline pipeline{
            .name   = rhi::backend::ResourceName(desc.name),
            .info   = {.layout = shader.layout},
            .layout = layout.value(),
        };
        VkComputePipelineCreateInfo info{};
        info.sType             = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        info.stage             = to_native_stage(shader);
        info.layout            = pipeline.layout.pipeline;
        info.basePipelineIndex = -1;

        const VolkDeviceTable& vk     = m_context.get_table();
        const Status           status = m_context.check(
            vk.vkCreateComputePipelines(
                m_context.get_device(),
                m_pipeline_cache,
                1,
                &info,
                m_context.get_callbacks(),
                &pipeline.handle
            ),
            "create a compute pipeline"
        );
        if (!status) {
            return status;
        }

        m_context.set_name(VK_OBJECT_TYPE_PIPELINE, to_object(pipeline.handle), desc.name.view());
        {
            const std::lock_guard lock(m_mutex);
            if (m_compute_pipelines.available() > m_retired_compute_pipelines.size()) {
                return m_compute_pipelines.emplace(pipeline);
            }
        }

        vk.vkDestroyPipeline(m_context.get_device(), pipeline.handle, m_context.get_callbacks());
        return StatusCode::OutOfCapacity;
    }

    void VulkanDevice::destroy(rhi::BufferHandle buffer) noexcept {
        const std::lock_guard lock(m_mutex);
        const VulkanBuffer&   state = m_buffers.get(buffer);
        m_retired_buffers.push(
            m_frame_number,
            {.handle = state.handle, .allocation = state.allocation, .charge = state.charge, .memory = state.memory}
        );
        m_buffers.destroy(buffer);
    }

    void VulkanDevice::destroy(rhi::TextureHandle texture) noexcept {
        const std::lock_guard lock(m_mutex);
        const VulkanTexture&  state = m_textures.get(texture);
        WG_VERIFY(!state.is_swapchain, "The swapchain owns its images");
        for (rhi::TextureViewHandle view = state.first_view; view;) {
            const VulkanTextureView&     current = m_views.get(view);
            const rhi::TextureViewHandle next    = current.next;
            m_retired_views.push(m_frame_number, {.native = current.native, .sampled_index = current.sampled_index});
            m_views.destroy(view);
            view = next;
        }

        m_retired_textures.push(
            m_frame_number,
            {.handle = state.handle, .allocation = state.allocation, .charge = state.charge}
        );
        m_textures.destroy(texture);
    }

    void VulkanDevice::destroy(rhi::TextureViewHandle view) noexcept {
        const std::lock_guard    lock(m_mutex);
        const VulkanTextureView& state   = m_views.get(view);
        VulkanTexture&           texture = m_textures.get(state.texture);
        WG_VERIFY(texture.default_view != view, "The default view belongs to the texture");
        if (state.next) {
            m_views.get(state.next).previous = state.previous;
        }

        (state.previous ? m_views.get(state.previous).next : texture.first_view) = state.next;
        m_retired_views.push(m_frame_number, {.native = state.native, .sampled_index = state.sampled_index});
        m_views.destroy(view);
    }

    void VulkanDevice::destroy(rhi::SamplerHandle sampler) noexcept {
        const std::lock_guard lock(m_mutex);
        const VulkanSampler&  state = m_samplers.get(sampler);
        m_retired_samplers.push(m_frame_number, {.handle = state.handle, .index = state.index});
        m_samplers.destroy(sampler);
    }

    void VulkanDevice::destroy(rhi::ShaderHandle shader) noexcept {
        const std::lock_guard lock(m_mutex);
        m_context.get_table()
            .vkDestroyShaderModule(m_context.get_device(), m_shaders.get(shader).handle, m_context.get_callbacks());
        m_shaders.destroy(shader);
    }

    void VulkanDevice::destroy(rhi::GraphicsPipelineHandle pipeline) noexcept {
        const std::lock_guard lock(m_mutex);
        m_retired_graphics_pipelines.push(m_frame_number, m_graphics_pipelines.get(pipeline).handle);
        m_graphics_pipelines.destroy(pipeline);
    }

    void VulkanDevice::destroy(rhi::ComputePipelineHandle pipeline) noexcept {
        const std::lock_guard lock(m_mutex);
        m_retired_compute_pipelines.push(m_frame_number, m_compute_pipelines.get(pipeline).handle);
        m_compute_pipelines.destroy(pipeline);
    }

    rhi::TextureViewHandle VulkanDevice::get_default_view(rhi::TextureHandle texture) const noexcept {
        return get(texture).default_view;
    }

    rhi::TextureIndex VulkanDevice::get_shader_index(rhi::TextureViewHandle view) const noexcept {
        const u32 index = get(view).sampled_index;
        WG_ASSERT(index != 0, "The texture lacks the Sampled usage");
        return {.value = index};
    }

    rhi::SamplerIndex VulkanDevice::get_shader_index(rhi::SamplerHandle sampler) const noexcept {
        return {.value = get(sampler).index};
    }

    Span<byte> VulkanDevice::get_mapped_data(rhi::BufferHandle buffer) const noexcept {
        const VulkanBuffer& state = get(buffer);
        return state.data ? Span<byte>(state.data, static_cast<usize>(state.size)) : Span<byte>{};
    }

    Result<usize> VulkanDevice::read_pipeline_cache(Span<byte> buffer) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        usize          size   = buffer.size();
        const VkResult result = m_context.get_table().vkGetPipelineCacheData(
            m_context.get_device(),
            m_pipeline_cache,
            &size,
            buffer.empty() ? nullptr : buffer.data()
        );
        if (result == VK_INCOMPLETE) {
            return StatusCode::OutOfCapacity;
        }

        if (const Status status = m_context.check(result, "read the pipeline cache"); !status) {
            return status;
        }

        return size;
    }

    Status VulkanDevice::begin_frame() noexcept {
        WG_PROFILE_SCOPE("begin gpu frame");
        WG_VERIFY(is_main_thread(), "Begin frames on the main thread");
        WG_VERIFY(!m_is_in_frame.exchange(true), "End the previous frame first");

        // Only the main thread changes the frame number.
        const u64 frame = m_frame_number + 1;
        m_frame_slot    = static_cast<u32>(frame % m_frames_in_flight);
        static_cast<void>(wait_for_frame(m_frame_slot));
        m_profiler.begin_frame(m_frame_slot);

        const usize lists = static_cast<usize>(m_recording_slots) * QUEUE_COUNT;
        for (usize list = m_frame_slot * lists; list < (m_frame_slot + 1) * lists; ++list) {
            if (m_command_buffers_used[list] != 0 && !is_lost()) {
                static_cast<void>(m_context.check(
                    m_context.get_table().vkResetCommandPool(m_context.get_device(), m_command_pools[list], 0),
                    "reset a command pool"
                ));
            }

            m_command_buffers_used[list] = 0;
        }

        for (u32 slot = 0; slot < m_recording_slots; ++slot) {
            m_set_allocators[m_frame_slot * m_recording_slots + slot].reset();
        }

        const u64 budget = std::min(m_budget_limit, m_context.read_memory_budget(frame));
        {
            const std::lock_guard lock(m_mutex);
            m_frame_number  = frame;
            m_memory_budget = budget;
            if (frame >= m_frames_in_flight) {
                release_retired(frame - m_frames_in_flight);
            }
        }

        m_frame_values[m_frame_slot] = {};
        m_has_failed_submission      = false;
        m_frame_used.store(0, std::memory_order_relaxed);
        publish_notifications();
        return is_lost() ? StatusCode::DeviceLost : StatusCode::Ok;
    }

    void VulkanDevice::end_frame() noexcept {
        WG_PROFILE_SCOPE("end gpu frame");
        WG_VERIFY(is_main_thread(), "End frames on the main thread");
        WG_VERIFY(m_is_in_frame, "No frame has begun");
        const u32 lists = m_recording_slots * QUEUE_COUNT;
        for (u32 list = 0; list < lists; ++list) {
            const u32 used = m_command_buffers_used[m_frame_slot * lists + list];
            for (u32 i = 0; i < used; ++i) {
                rhi::backend::CommandChecker& checker =
                    m_command_buffers[list * m_command_buffers_per_list + i].get_checker();
                WG_ASSERT(
                    checker.get_state() == rhi::backend::CommandChecker::State::Free,
                    "Submit or discard every command buffer before its frame ends"
                );
                checker.recycle();
            }
        }

        m_swapchains.for_each([&](rhi::SwapchainHandle, VulkanSwapchain& swapchain) {
            WG_ASSERT(
                !swapchain.is_acquired || m_has_failed_submission || is_lost(),
                "Present every acquired image before the frame ends"
            );

            // An image that was not presented stays with the application until the swapchain is replaced.
            swapchain.is_outdated = swapchain.is_outdated || swapchain.is_acquired;
            swapchain.is_acquired = false;
        });
        complete_stats();
        m_is_in_frame = false;
    }

    Status VulkanDevice::wait_idle() noexcept {
        WG_PROFILE_SCOPE("wait for gpu");
        WG_VERIFY(is_main_thread() && !m_is_in_frame, "Wait on the main thread outside a frame");
        static_cast<void>(
            m_context.check(m_context.get_table().vkDeviceWaitIdle(m_context.get_device()), "wait for the device")
        );
        {
            const std::lock_guard lock(m_mutex);
            release_retired(m_frame_number);
        }

        publish_notifications();
        return is_lost() ? StatusCode::DeviceLost : StatusCode::Ok;
    }

    Result<rhi::FrameData> VulkanDevice::allocate_frame_data(u64 size, u64 alignment) noexcept {
        WG_ASSERT(m_is_in_frame, "Allocate frame data during a frame");
        WG_VERIFY(size != 0 && is_valid_alignment(static_cast<usize>(alignment)));

        const u64 base   = m_frame_slot * m_frame_capacity;
        u64       used   = m_frame_used.load(std::memory_order_relaxed);
        u64       offset = 0;
        do {
            offset = ((base + used + alignment - 1) & ~(alignment - 1)) - base;
            if (offset > m_frame_capacity || size > m_frame_capacity - offset) {
                return StatusCode::OutOfCapacity;
            }
        } while (!m_frame_used.compare_exchange_weak(used, offset + size, std::memory_order_relaxed));

        return rhi::FrameData{
            .data   = m_frame_data.subspan(static_cast<usize>(base + offset), static_cast<usize>(size)),
            .buffer = m_frame_buffer,
            .offset = static_cast<u32>(base + offset),
        };
    }

    rhi::CommandBuffer& VulkanDevice::acquire_command_buffer(rhi::QueueType queue, u32 recording_slot) noexcept {
        WG_VERIFY(m_is_in_frame, "Acquire command buffers during a frame");
        WG_VERIFY(recording_slot < m_recording_slots, "The recording slot exceeds the device limit");
        WG_VERIFY(queue < rhi::QueueType::Count);
        const u32 list       = recording_slot * QUEUE_COUNT + static_cast<u32>(queue);
        const u32 frame_list = m_frame_slot * m_recording_slots * QUEUE_COUNT + list;
        u32&      used       = m_command_buffers_used[frame_list];
        WG_VERIFY(used < m_command_buffers_per_list, "The frame exceeds DeviceDesc::max_command_buffers");
        const u32            position       = used++;
        VulkanCommandBuffer& command_buffer = m_command_buffers[list * m_command_buffers_per_list + position];
        command_buffer.begin(
            m_native_buffers[static_cast<usize>(frame_list) * m_command_buffers_per_list + position],
            m_set_allocators[m_frame_slot * m_recording_slots + recording_slot]
        );
        return command_buffer;
    }

    void VulkanDevice::discard(rhi::CommandBuffer& command_buffer) noexcept {
        auto& state = static_cast<VulkanCommandBuffer&>(command_buffer);
        WG_ASSERT(
            state.get_checker().get_state() == rhi::backend::CommandChecker::State::Closed,
            "Close the command buffer first"
        );
        state.get_checker().recycle();
    }

    Result<rhi::SubmitPoint> VulkanDevice::submit(const rhi::SubmitDesc& desc) noexcept {
        WG_PROFILE_SCOPE("submit gpu work");
        WG_ASSERT(m_is_in_frame, "Submit during a frame");
        WG_VERIFY(desc.queue < rhi::QueueType::Count);

        Status recorded;
        m_command_infos.clear();
        for (rhi::CommandBuffer* const command_buffer : desc.command_buffers) {
            auto& state = static_cast<VulkanCommandBuffer&>(*command_buffer);
            WG_ASSERT(
                state.get_checker().get_state() == rhi::backend::CommandChecker::State::Closed,
                "Submit closed command buffers once"
            );
            WG_ASSERT(state.get_queue() == desc.queue, "The command buffer was recorded for another queue");
            state.get_checker().recycle();
            if (recorded) {
                recorded = state.get_status();
            }

            VkCommandBufferSubmitInfo info{};
            info.sType         = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
            info.commandBuffer = state.get_native();
            m_command_infos.push_back(info);
        }

        m_wait_infos.clear();
        for ([[maybe_unused]] const rhi::SwapchainHandle handle : desc.swapchains) {
            WG_ASSERT(
                m_swapchains.get(handle).is_acquired || is_lost(),
                "Acquire the swapchain before rendering to it"
            );
        }

        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (!recorded) {
            m_has_failed_submission = true;
            return recorded;
        }

        SubmitValues waits{};
        for (const rhi::SubmitPoint point : desc.wait_points) {
            const auto queue = static_cast<usize>(point.queue);
            WG_VERIFY(point.queue < rhi::QueueType::Count);
            WG_ASSERT(
                point.value <= m_submitted[queue].load(std::memory_order_relaxed),
                "The submission waits for a point that does not exist"
            );
            waits[queue] = std::max(waits[queue], point.value);
        }

        for (u32 queue = 0; queue < QUEUE_COUNT; ++queue) {
            if (waits[queue] != 0) {
                m_wait_infos.push_back(
                    make_semaphore_info(m_timelines[queue], waits[queue], VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT)
                );
            }
        }

        for (const rhi::SwapchainHandle handle : desc.swapchains) {
            const VulkanSwapchain& swapchain = m_swapchains.get(handle);
            if (swapchain.pending_wait != VK_NULL_HANDLE) {
                m_wait_infos.push_back(make_semaphore_info(swapchain.pending_wait, 0, SWAPCHAIN_STAGES));
            }
        }

        const auto                  index = static_cast<usize>(desc.queue);
        const u64                   value = m_submitted[index].load(std::memory_order_relaxed) + 1;
        const VkSemaphoreSubmitInfo signal =
            make_semaphore_info(m_timelines[index], value, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
        VkSubmitInfo2 info{};
        info.sType                    = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
        info.waitSemaphoreInfoCount   = static_cast<u32>(m_wait_infos.size());
        info.pWaitSemaphoreInfos      = m_wait_infos.data();
        info.commandBufferInfoCount   = static_cast<u32>(m_command_infos.size());
        info.pCommandBufferInfos      = m_command_infos.data();
        info.signalSemaphoreInfoCount = 1;
        info.pSignalSemaphoreInfos    = &signal;
        {
            const std::lock_guard lock(m_context.get_queue_mutex());
            const Status          status = m_context.check(
                m_context.get_table().vkQueueSubmit2(m_context.get_queue(desc.queue), 1, &info, VK_NULL_HANDLE),
                "submit work"
            );
            if (!status) {
                m_has_failed_submission = true;
                return status;
            }
        }

        m_submitted[index].store(value, std::memory_order_release);
        m_frame_values[m_frame_slot][index] = value;
        for (const rhi::SwapchainHandle handle : desc.swapchains) {
            VulkanSwapchain& swapchain = m_swapchains.get(handle);
            swapchain.pending_wait     = VK_NULL_HANDLE;
            swapchain.is_rendered      = true;
        }

        for (const rhi::CommandBuffer* const command_buffer : desc.command_buffers) {
            const auto& state = static_cast<const VulkanCommandBuffer&>(*command_buffer);
            m_profiler.submit(desc.queue, state.get_regions());
#if WG_ENABLE_STATS
            m_frame_stats.commands += state.get_checker().get_stats();
#endif
        }

#if WG_ENABLE_STATS
        ++m_frame_stats.submissions;
        m_frame_stats.command_buffers += static_cast<u32>(desc.command_buffers.size());
#endif
        return rhi::SubmitPoint{.queue = desc.queue, .value = value};
    }

    bool VulkanDevice::is_complete(rhi::SubmitPoint point) const noexcept {
        WG_VERIFY(point.queue < rhi::QueueType::Count);
        const auto        index     = static_cast<usize>(point.queue);
        std::atomic<u64>& completed = m_completed[index];
        u64               known     = completed.load(std::memory_order_acquire);
        if (point.value <= known || is_lost()) {
            return true;
        }

        u64            value = 0;
        const VkResult result =
            m_context.get_table().vkGetSemaphoreCounterValue(m_context.get_device(), m_timelines[index], &value);
        if (result != VK_SUCCESS) {
            return result == VK_ERROR_DEVICE_LOST;
        }

        while (known < value && !completed.compare_exchange_weak(known, value, std::memory_order_acq_rel)) {
        }

        return point.value <= value;
    }

    Status VulkanDevice::notify(rhi::SubmitPoint point, rhi::CompletionQueue& queue, u64 user_data) noexcept {
        WG_VERIFY(point.queue < rhi::QueueType::Count);
        WG_ASSERT(
            point.value <= m_submitted[static_cast<usize>(point.queue)].load(std::memory_order_acquire),
            "The point does not exist"
        );
        const rhi::Completion completion{.status = StatusCode::DeviceLost, .user_data = user_data, .point = point};
        {
            const std::lock_guard lock(m_mutex);
            if (m_notifications.full() || !queue.try_reserve()) {
                return StatusCode::OutOfCapacity;
            }

            if (!is_lost()) {
                m_notifications.push_back({.queue = &queue, .completion = completion});
                return StatusCode::Ok;
            }
        }

        queue.publish(completion);
        return StatusCode::Ok;
    }

    Result<rhi::SwapchainHandle> VulkanDevice::create_swapchain(const rhi::SwapchainDesc& desc) noexcept {
        WG_VERIFY(is_main_thread(), "Create swapchains on the main thread");
        WG_VERIFY(m_needs_presentation, "Enable DeviceDesc::needs_presentation to create swapchains");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (const Status status = rhi::validate(desc); !status) {
            return status;
        }

        if (m_swapchains.full()) {
            return StatusCode::OutOfCapacity;
        }

        VulkanSwapchain swapchain{
            .name           = rhi::backend::ResourceName(desc.name),
            .surface_desc   = desc.surface,
            .requested_mode = desc.present_mode,
        };
        const auto initialize_native = [&]() -> Status {
            WG_TRY(create_surface(swapchain));
            for (u32 slot = 0; slot < m_frames_in_flight; ++slot) {
                WG_TRY(create_semaphore(swapchain.acquire_semaphores[slot]));
            }

            return create_images(swapchain, desc.width, desc.height);
        };
        if (const Status status = initialize_native(); !status) {
            const std::lock_guard lock(m_mutex);
            destroy_native(swapchain);
            return status;
        }

        const std::lock_guard lock(m_mutex);
        return m_swapchains.emplace(swapchain);
    }

    void VulkanDevice::destroy(rhi::SwapchainHandle swapchain) noexcept {
        WG_VERIFY(is_main_thread() && !m_is_in_frame, "Destroy swapchains on the main thread outside a frame");
        VulkanSwapchain& state = m_swapchains.get(swapchain);
        static_cast<void>(wait_for_swapchain(state));

        const std::lock_guard lock(m_mutex);
        destroy_native(state);
        m_swapchains.destroy(swapchain);
    }

    Status VulkanDevice::resize(rhi::SwapchainHandle swapchain, u32 width, u32 height) noexcept {
        WG_PROFILE_SCOPE("resize swapchain");
        WG_VERIFY(is_main_thread(), "Resize swapchains on the main thread");
        VulkanSwapchain& state = m_swapchains.get(swapchain);
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (width == 0 || height == 0) {
            return StatusCode::InvalidArgument;
        }

        WG_VERIFY(!state.is_acquired, "Present the acquired image before resizing");
        WG_TRY(wait_for_swapchain(state));
        if (state.is_surface_lost) {
            {
                const std::lock_guard lock(m_mutex);
                destroy_surface(state);
            }

            WG_TRY(create_surface(state));
            state.is_surface_lost = false;
        }

        const Status status = create_images(state, width, height);
        if (state.is_surface_lost) {
            state.is_outdated = true;
            return StatusCode::Ok; // The next acquisition reports an outdated swapchain again.
        }

        state.is_outdated = !status.is_ok();
        return status;
    }

    rhi::SwapchainInfo VulkanDevice::get_swapchain_info(rhi::SwapchainHandle swapchain) const noexcept {
        return m_swapchains.get(swapchain).info;
    }

    Result<rhi::SwapchainImage> VulkanDevice::acquire(rhi::SwapchainHandle swapchain) noexcept {
        WG_PROFILE_SCOPE("acquire swapchain image");
        WG_VERIFY(is_main_thread() && m_is_in_frame, "Acquire images on the main thread during a frame");
        VulkanSwapchain& state = m_swapchains.get(swapchain);
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        WG_VERIFY(!state.is_acquired, "The swapchain already has an acquired image");
        if (state.handle == VK_NULL_HANDLE || state.is_outdated) {
            return rhi::SwapchainImage{};
        }

        const VkSemaphore semaphore = state.acquire_semaphores[m_frame_slot];
        const VkResult    result    = m_context.get_table().vkAcquireNextImageKHR(
            m_context.get_device(),
            state.handle,
            NO_TIMEOUT,
            semaphore,
            VK_NULL_HANDLE,
            &state.image_index
        );
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            return rhi::SwapchainImage{};
        }

        if (const Status status = check_surface(state, result, "acquire a swapchain image"); !status) {
            return state.is_surface_lost ? Result<rhi::SwapchainImage>(rhi::SwapchainImage{}) : status;
        }

        state.is_acquired  = true;
        state.is_rendered  = false;
        state.pending_wait = semaphore;
        return rhi::SwapchainImage{
            .state   = result == VK_SUBOPTIMAL_KHR ? rhi::SwapchainState::Suboptimal : rhi::SwapchainState::Ready,
            .texture = state.images[state.image_index],
        };
    }

    Status VulkanDevice::present(Span<const rhi::SwapchainHandle> swapchains) noexcept {
        WG_PROFILE_SCOPE("present");
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        if (swapchains.empty()) {
            return StatusCode::Ok;
        }

        m_wait_infos.clear();
        m_signal_infos.clear();
        m_present_semaphores.clear();
        m_present_swapchains.clear();
        m_present_indices.clear();
        m_present_results.clear();
        m_presented.clear();
        for (const rhi::SwapchainHandle handle : swapchains) {
            VulkanSwapchain& swapchain = m_swapchains.get(handle);
            WG_VERIFY(swapchain.is_acquired, "Acquire the image before presenting it");
            if (!swapchain.is_rendered && m_has_failed_submission) {
                continue; // The image has no contents. Ending the frame marks the swapchain as outdated.
            }

            WG_ASSERT(swapchain.is_rendered, "Name the swapchain in the submission that renders to it");
            if (swapchain.pending_wait != VK_NULL_HANDLE) {
                m_wait_infos.push_back(
                    make_semaphore_info(swapchain.pending_wait, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT)
                );
            }

            const VkSemaphore semaphore = swapchain.present_semaphores[swapchain.image_index];
            m_signal_infos.push_back(make_semaphore_info(semaphore, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT));
            m_present_semaphores.push_back(semaphore);
            m_present_swapchains.push_back(swapchain.handle);
            m_present_indices.push_back(swapchain.image_index);
            m_present_results.push_back(VK_SUCCESS);
            m_presented.push_back(&swapchain);
        }

        if (m_presented.empty()) {
            return StatusCode::Ok;
        }

        // The frame also waits for this submission, so its semaphores are free when the frame slot returns.
        constexpr auto GRAPHICS = static_cast<usize>(rhi::QueueType::Graphics);
        const u64      value    = m_submitted[GRAPHICS].load(std::memory_order_relaxed) + 1;
        m_signal_infos.push_back(
            make_semaphore_info(m_timelines[GRAPHICS], value, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT)
        );
        VkSubmitInfo2 submit_info{};
        submit_info.sType                    = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
        submit_info.waitSemaphoreInfoCount   = static_cast<u32>(m_wait_infos.size());
        submit_info.pWaitSemaphoreInfos      = m_wait_infos.data();
        submit_info.signalSemaphoreInfoCount = static_cast<u32>(m_signal_infos.size());
        submit_info.pSignalSemaphoreInfos    = m_signal_infos.data();

        VkPresentInfoKHR present_info{};
        present_info.sType              = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present_info.waitSemaphoreCount = static_cast<u32>(m_present_semaphores.size());
        present_info.pWaitSemaphores    = m_present_semaphores.data();
        present_info.swapchainCount     = static_cast<u32>(m_present_swapchains.size());
        present_info.pSwapchains        = m_present_swapchains.data();
        present_info.pImageIndices      = m_present_indices.data();
        present_info.pResults           = m_present_results.data();

        const VolkDeviceTable& vk    = m_context.get_table();
        const VkQueue          queue = m_context.get_queue(rhi::QueueType::Graphics);
        const std::lock_guard  lock(m_context.get_queue_mutex());
        if (const Status status =
                m_context.check(vk.vkQueueSubmit2(queue, 1, &submit_info, VK_NULL_HANDLE), "submit presentation");
            !status) {
            m_has_failed_submission = true;
            return status;
        }

        m_submitted[GRAPHICS].store(value, std::memory_order_release);
        m_frame_values[m_frame_slot][GRAPHICS] = value;
        for (VulkanSwapchain* const swapchain : m_presented) {
            swapchain->pending_wait = VK_NULL_HANDLE;
            swapchain->is_acquired  = false;
        }

        const VkResult combined = vk.vkQueuePresentKHR(queue, &present_info);
        if (combined == VK_ERROR_DEVICE_LOST) {
            return m_context.check(combined, "present");
        }

        // One failing window must not affect the others. The next acquisition reports outdated swapchains.
        Status status;
        bool   has_failed_window = false;
        for (usize i = 0; i < m_presented.size(); ++i) {
            const VkResult result = m_present_results[i];
            has_failed_window     = has_failed_window || result < 0;
            if (result == VK_ERROR_OUT_OF_DATE_KHR) {
                continue;
            }

            VulkanSwapchain& swapchain = *m_presented[i];
            const Status     presented = check_surface(swapchain, result, "present a swapchain");
            if (!presented && !swapchain.is_surface_lost) {
                swapchain.is_outdated = true;
                status                = status ? presented : status;
            }
        }

        return has_failed_window ? status : m_context.check(combined, "present");
    }

    rhi::backend::BufferInfo VulkanDevice::get_info(rhi::BufferHandle buffer) const noexcept {
        const VulkanBuffer& state = get(buffer);
        return {.size = state.size, .usage = state.usage};
    }

    rhi::backend::TextureInfo VulkanDevice::get_info(rhi::TextureHandle texture) const noexcept {
        const VulkanTexture& state = get(texture);
        return {.desc = state.desc, .is_swapchain = state.is_swapchain};
    }

    rhi::backend::TextureViewInfo VulkanDevice::get_info(rhi::TextureViewHandle view) const noexcept {
        const VulkanTextureView& state = get(view);
        return {.texture = state.texture, .range = state.range};
    }

    rhi::backend::PipelineInfo VulkanDevice::get_info(rhi::GraphicsPipelineHandle pipeline) const noexcept {
        return get(pipeline).info;
    }

    rhi::backend::PipelineInfo VulkanDevice::get_info(rhi::ComputePipelineHandle pipeline) const noexcept {
        return get(pipeline).info;
    }

    void VulkanDevice::verify(rhi::SamplerHandle sampler) const noexcept {
        WG_VERIFY(m_samplers.is_valid(sampler), "Stale sampler handle");
    }

    Status VulkanDevice::initialize_pools(const rhi::DeviceDesc& desc) noexcept {
        const rhi::ResourceLimits& limits = desc.limits;
        const AllocationMeta       meta   = WG_ALLOC_META("vulkan resources");
        WG_TRY(m_buffers.try_reserve(limits.buffers, meta));
        WG_TRY(m_textures.try_reserve(limits.textures, meta));
        WG_TRY(m_views.try_reserve(limits.texture_views, meta));
        WG_TRY(m_samplers.try_reserve(limits.samplers, meta));
        WG_TRY(m_shaders.try_reserve(limits.shaders, meta));
        WG_TRY(m_graphics_pipelines.try_reserve(limits.graphics_pipelines, meta));
        WG_TRY(m_compute_pipelines.try_reserve(limits.compute_pipelines, meta));
        WG_TRY(m_swapchains.try_reserve(limits.swapchains, meta));
        WG_TRY(m_retired_buffers.initialize(limits.buffers, meta));
        WG_TRY(m_retired_textures.initialize(limits.textures, meta));
        WG_TRY(m_retired_views.initialize(limits.texture_views, meta));
        WG_TRY(m_retired_samplers.initialize(limits.samplers, meta));
        WG_TRY(m_retired_graphics_pipelines.initialize(limits.graphics_pipelines, meta));
        WG_TRY(m_retired_compute_pipelines.initialize(limits.compute_pipelines, meta));
        WG_TRY(m_present_semaphores.try_reserve(limits.swapchains, meta));
        WG_TRY(m_present_swapchains.try_reserve(limits.swapchains, meta));
        WG_TRY(m_present_indices.try_reserve(limits.swapchains, meta));
        WG_TRY(m_present_results.try_reserve(limits.swapchains, meta));
        WG_TRY(m_presented.try_reserve(limits.swapchains, meta));
        WG_TRY(m_wait_infos.try_reserve(QUEUE_COUNT + limits.swapchains, meta));
        WG_TRY(m_signal_infos.try_reserve(QUEUE_COUNT + limits.swapchains, meta));
        WG_TRY(m_notifications.try_reserve(desc.max_notifications, meta));
        return m_publishing.try_reserve(desc.max_notifications, meta);
    }

    Status VulkanDevice::initialize_command_buffers(const rhi::DeviceDesc& desc) noexcept {
        const AllocationMeta meta        = WG_ALLOC_META("vulkan command buffers");
        const usize          lists       = static_cast<usize>(desc.recording_slot_count) * QUEUE_COUNT;
        const usize          count       = lists * desc.max_command_buffers;
        const usize          frame_lists = lists * m_frames_in_flight;
        const usize          sets        = static_cast<usize>(desc.recording_slot_count) * m_frames_in_flight;
        m_recording_slots                = desc.recording_slot_count;
        m_command_buffers_per_list       = desc.max_command_buffers;
        WG_TRY(m_command_infos.try_reserve(count / QUEUE_COUNT, meta));
        WG_TRY(m_command_buffers_used.try_reserve(frame_lists, meta));
        WG_TRY(m_command_pools.try_reserve(frame_lists, meta));
        WG_TRY(m_native_buffers.try_reserve(count * m_frames_in_flight, meta));

        m_set_allocators = try_allocate_storage<VulkanSetAllocator>(m_allocator, sets, meta);
        if (!m_set_allocators) {
            return StatusCode::OutOfMemory;
        }

        while (m_set_allocator_count < sets) {
            VulkanSetAllocator* const allocator =
                std::construct_at(m_set_allocators + m_set_allocator_count++, m_context);
            WG_TRY(allocator->initialize());
        }

        m_command_buffers = try_allocate_storage<VulkanCommandBuffer>(m_allocator, count, meta);
        if (!m_command_buffers) {
            return StatusCode::OutOfMemory;
        }

        while (m_command_buffer_count < count) {
            const usize list = m_command_buffer_count / m_command_buffers_per_list;
            std::construct_at(
                m_command_buffers + m_command_buffer_count++,
                *this,
                static_cast<rhi::QueueType>(list % QUEUE_COUNT)
            );
        }

        const VolkDeviceTable& vk = m_context.get_table();
        for (usize list = 0; list < frame_lists; ++list) {
            VkCommandPoolCreateInfo pool_info{};
            pool_info.sType            = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            pool_info.flags            = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
            pool_info.queueFamilyIndex = m_context.get_family(static_cast<rhi::QueueType>(list % QUEUE_COUNT));
            VkCommandPool pool         = VK_NULL_HANDLE;
            WG_TRY(m_context.check(
                vk.vkCreateCommandPool(m_context.get_device(), &pool_info, m_context.get_callbacks(), &pool),
                "create a command pool"
            ));
            m_command_pools.push_back(pool);
            m_command_buffers_used.push_back(0);

            const usize first = m_native_buffers.size();
            for (u32 i = 0; i < m_command_buffers_per_list; ++i) {
                m_native_buffers.push_back(VK_NULL_HANDLE);
            }

            VkCommandBufferAllocateInfo buffer_info{};
            buffer_info.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            buffer_info.commandPool        = pool;
            buffer_info.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            buffer_info.commandBufferCount = m_command_buffers_per_list;
            WG_TRY(m_context.check(
                vk.vkAllocateCommandBuffers(m_context.get_device(), &buffer_info, &m_native_buffers[first]),
                "allocate command buffers"
            ));
        }

        return StatusCode::Ok;
    }

    Status VulkanDevice::initialize_frames(const rhi::DeviceDesc& desc) noexcept {
        for (VkSemaphore& timeline : m_timelines) {
            VkSemaphoreTypeCreateInfo type_info{};
            type_info.sType         = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
            type_info.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
            WG_TRY(create_semaphore(timeline, &type_info));
        }

        // Slots start at a multiple of the binding alignment, so offsets of small allocations stay aligned.
        constexpr u64 ALIGNMENT = rhi::BUFFER_BINDING_ALIGNMENT;
        if (desc.frame_data_size > std::numeric_limits<u32>::max() / m_frames_in_flight - ALIGNMENT) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "The frame data of all frames must fit into 4 GiB");
            return StatusCode::InvalidArgument;
        }

        m_frame_capacity = (desc.frame_data_size + ALIGNMENT - 1) & ~(ALIGNMENT - 1);

        const Result<rhi::BufferHandle> buffer = create_buffer({
            .name   = "frame data",
            .size   = m_frame_capacity * m_frames_in_flight,
            .usage  = FRAME_DATA_USAGE,
            .memory = rhi::MemoryKind::Upload,
        });
        WG_TRY(buffer.status());
        m_frame_buffer = buffer.value();
        m_frame_data   = get_mapped_data(m_frame_buffer);
        return StatusCode::Ok;
    }

    Status VulkanDevice::initialize_pipeline_cache(Span<const byte> data) noexcept {
        [[maybe_unused]] const VkPhysicalDeviceProperties& properties = m_context.get_adapter().properties;
        VkPipelineCacheHeaderVersionOne                    header{};
        bool                                               is_valid = data.size() >= sizeof(header);
        if (is_valid) {
            std::memcpy(&header, data.data(), sizeof(header));
            is_valid = header.headerSize >= sizeof(header) && header.headerSize <= data.size()
                       && header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE
                       && header.vendorID == properties.vendorID && header.deviceID == properties.deviceID
                       && std::ranges::equal(header.pipelineCacheUUID, properties.pipelineCacheUUID);
        }

        if (!is_valid && !data.empty()) {
            WG_LOG_INFO(LOG_RHI_VULKAN, "The pipeline cache belongs to another GPU or driver and starts empty");
        }

        VkPipelineCacheCreateInfo info{};
        info.sType           = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
        info.initialDataSize = is_valid ? data.size() : 0;
        info.pInitialData    = is_valid ? data.data() : nullptr;
        return m_context.check(
            m_context.get_table()
                .vkCreatePipelineCache(m_context.get_device(), &info, m_context.get_callbacks(), &m_pipeline_cache),
            "create the pipeline cache"
        );
    }

    void VulkanDevice::read_format_features() noexcept {
        for (usize i = 1; i < m_format_features.size(); ++i) {
            VkFormatProperties properties{};
            m_context.get_instance_table().vkGetPhysicalDeviceFormatProperties(
                m_context.get_adapter().handle,
                to_vulkan(static_cast<rhi::Format>(i)),
                &properties
            );
            m_format_features[i] = properties.optimalTilingFeatures;
        }
    }

    void VulkanDevice::release_resources() noexcept {
        const VolkDeviceTable&       vk        = m_context.get_table();
        const VkDevice               device    = m_context.get_device();
        const VkAllocationCallbacks* callbacks = m_context.get_callbacks();
        m_swapchains.for_each([&](rhi::SwapchainHandle, VulkanSwapchain& swapchain) { destroy_native(swapchain); });
        m_views.for_each([&](rhi::TextureViewHandle, const VulkanTextureView& view) { destroy_native(view.native); });
        m_textures.for_each([&](rhi::TextureHandle, const VulkanTexture& texture) {
            vmaDestroyImage(m_context.get_memory(), texture.handle, texture.allocation);
        });
        m_buffers.for_each([&](rhi::BufferHandle, const VulkanBuffer& buffer) {
            vmaDestroyBuffer(m_context.get_memory(), buffer.handle, buffer.allocation);
        });
        m_samplers.for_each([&](rhi::SamplerHandle, const VulkanSampler& sampler) {
            vk.vkDestroySampler(device, sampler.handle, callbacks);
        });
        m_shaders.for_each([&](rhi::ShaderHandle, const VulkanShader& shader) {
            vk.vkDestroyShaderModule(device, shader.handle, callbacks);
        });
        m_graphics_pipelines.for_each([&](rhi::GraphicsPipelineHandle, const VulkanPipeline& pipeline) {
            vk.vkDestroyPipeline(device, pipeline.handle, callbacks);
        });
        m_compute_pipelines.for_each([&](rhi::ComputePipelineHandle, const VulkanPipeline& pipeline) {
            vk.vkDestroyPipeline(device, pipeline.handle, callbacks);
        });
    }

    void VulkanDevice::report_leaks() noexcept {
        report_leaks_in(m_buffers, "buffer");
        report_leaks_in(m_samplers, "sampler");
        report_leaks_in(m_shaders, "shader");
        report_leaks_in(m_graphics_pipelines, "graphics pipeline");
        report_leaks_in(m_compute_pipelines, "compute pipeline");
        report_leaks_in(m_swapchains, "swapchain");
        m_textures.for_each([](rhi::TextureHandle, const VulkanTexture& texture) {
            if (!texture.is_swapchain) {
                WG_LOG_WARNING(LOG_RHI_VULKAN, "Leaked texture '{}'", texture.name.view());
            }
        });
    }

    bool VulkanDevice::try_charge(rhi::MemoryKind memory, u64 size) noexcept {
        const std::lock_guard lock(m_mutex);
        u64                   used = 0;
        for (const u64 kind : m_memory_used) {
            used += kind;
        }

        // The driver can lower the budget below the current use at any time.
        if (used > m_memory_budget || size > m_memory_budget - used) {
            return false;
        }

        m_memory_used[static_cast<usize>(memory)] += size;
        return true;
    }

    void VulkanDevice::refund(rhi::MemoryKind memory, u64 size) noexcept {
        const std::lock_guard lock(m_mutex);
        m_memory_used[static_cast<usize>(memory)] -= size;
    }

    Status VulkanDevice::check_image(const VkImageCreateInfo& info, [[maybe_unused]] StringView name) noexcept {
        VkImageFormatProperties limits{};
        const VkResult          result = m_context.get_instance_table().vkGetPhysicalDeviceImageFormatProperties(
            m_context.get_adapter().handle,
            info.format,
            info.imageType,
            info.tiling,
            info.usage,
            info.flags,
            &limits
        );
        if (result != VK_ERROR_FORMAT_NOT_SUPPORTED) {
            WG_TRY(m_context.check(result, "query texture support"));
            if (info.extent.width <= limits.maxExtent.width && info.extent.height <= limits.maxExtent.height
                && info.extent.depth <= limits.maxExtent.depth && info.mipLevels <= limits.maxMipLevels
                && info.arrayLayers <= limits.maxArrayLayers) {
                return StatusCode::Ok;
            }
        }

        WG_LOG_ERROR(LOG_RHI_VULKAN, "The GPU does not support the format of texture '{}' at this size", name);
        return StatusCode::Unsupported;
    }

    Status VulkanDevice::create_native_texture(const rhi::TextureDesc& desc, VulkanTexture& texture) noexcept {
        const bool is_cube_array = desc.type == rhi::TextureType::Cube && desc.layer_count > 6;
        if (!supports_format(desc.format, desc.usage) || (is_cube_array && !m_context.get_adapter().has_cube_arrays)) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "The GPU does not support the format of texture '{}'", desc.name.view());
            return StatusCode::Unsupported;
        }

        const VkImageCreateInfo info = make_image_info(desc);
        WG_TRY(check_image(info, desc.name.view()));

        VkDeviceImageMemoryRequirements query{};
        query.sType       = VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS;
        query.pCreateInfo = &info;
        VkMemoryRequirements2 requirements{};
        requirements.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
        m_context.get_table().vkGetDeviceImageMemoryRequirements(m_context.get_device(), &query, &requirements);

        texture.name        = rhi::backend::ResourceName(desc.name);
        texture.desc        = desc;
        texture.desc.name   = {};
        texture.charge      = requirements.memoryRequirements.size;
        texture.read_layout = select_read_layout(desc.usage);
        if (!try_charge(rhi::MemoryKind::GpuOnly, texture.charge)) {
            return StatusCode::OutOfMemory;
        }

        const VmaAllocationCreateInfo memory_info = make_memory_info(rhi::MemoryKind::GpuOnly);
        const Status                  status      = m_context.check(
            vmaCreateImage(m_context.get_memory(), &info, &memory_info, &texture.handle, &texture.allocation, nullptr),
            "create a texture"
        );
        if (!status) {
            refund(rhi::MemoryKind::GpuOnly, texture.charge);
            return status;
        }

        m_context.set_name(VK_OBJECT_TYPE_IMAGE, to_object(texture.handle), desc.name.view());
        return StatusCode::Ok;
    }

    Status VulkanDevice::create_native_views(
        const VulkanTexture&     texture,
        rhi::TextureType         type,
        const rhi::TextureRange& range,
        StringView               name,
        NativeViews&             views
    ) noexcept {
        const VkImageAspectFlags aspects = get_aspects(texture.desc.format);
        const auto               create =
            [&](VkImageViewType view_type, VkImageAspectFlags view_aspects, u32 mips, VkImageView& view) {
                VkImageViewCreateInfo info{};
                info.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                info.image            = texture.handle;
                info.viewType         = view_type;
                info.format           = to_vulkan(texture.desc.format);
                info.subresourceRange = {view_aspects, range.base_mip, mips, range.base_layer, range.layer_count};
                const Status status   = m_context.check(
                    m_context.get_table()
                        .vkCreateImageView(m_context.get_device(), &info, m_context.get_callbacks(), &view),
                    "create a texture view"
                );
                m_context.set_name(VK_OBJECT_TYPE_IMAGE_VIEW, to_object(view), name);
                return status;
            };

        // Shaders sample one aspect only, and attachments and writes address one mip of flat layers.
        const VkImageViewType    sampled_type    = get_sampled_type(type, range.layer_count);
        const VkImageAspectFlags sampled_aspects = aspects & ~VkImageAspectFlags{VK_IMAGE_ASPECT_STENCIL_BIT};
        const VkImageViewType    target_type = type == rhi::TextureType::Texture3D
                                                   ? VK_IMAGE_VIEW_TYPE_3D
                                                   : get_sampled_type(rhi::TextureType::Texture2D, range.layer_count);
        const bool               is_sampled  = texture.desc.usage.has(rhi::TextureUsage::Sampled);
        const bool               is_target   = texture.desc.usage.has_any(
            rhi::TextureUsage::RenderTarget | rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Writable
        );
        if (is_sampled) {
            WG_TRY(create(sampled_type, sampled_aspects, range.mip_count, views.sampled));
        }

        if (is_sampled && is_target && sampled_type == target_type && sampled_aspects == aspects
            && range.mip_count == 1) {
            views.target = views.sampled;
        } else if (is_target) {
            WG_TRY(create(target_type, aspects, 1, views.target));
        }

        return StatusCode::Ok;
    }

    void VulkanDevice::destroy_native(const NativeViews& views) noexcept {
        const VolkDeviceTable& vk = m_context.get_table();
        vk.vkDestroyImageView(m_context.get_device(), views.sampled, m_context.get_callbacks());
        if (views.target != views.sampled) {
            vk.vkDestroyImageView(m_context.get_device(), views.target, m_context.get_callbacks());
        }
    }

    rhi::TextureHandle VulkanDevice::add_texture(const VulkanTexture& texture, const NativeViews& views) noexcept {
        const rhi::TextureHandle handle     = m_textures.emplace(texture);
        m_textures.get(handle).default_view = add_view(handle, rhi::resolve({}, texture.desc), views);
        return handle;
    }

    rhi::TextureViewHandle VulkanDevice::add_view(
        rhi::TextureHandle       texture,
        const rhi::TextureRange& range,
        const NativeViews&       views
    ) noexcept {
        VulkanTexture&               owner = m_textures.get(texture);
        const rhi::TextureViewHandle view  = m_views.emplace(
            VulkanTextureView{
                .texture     = texture,
                .range       = range,
                .native      = views,
                .read_layout = owner.read_layout,
                .sampled_index =
                    views.sampled != VK_NULL_HANDLE ? m_bindless.add_texture(views.sampled, owner.read_layout) : 0,
                .next = owner.first_view,
            }
        );
        if (owner.first_view) {
            m_views.get(owner.first_view).previous = view;
        }

        owner.first_view = view;
        return view;
    }

    bool VulkanDevice::has_view_space(Flags<rhi::TextureUsage> usage) const noexcept {
        return m_views.available() > m_retired_views.size()
               && (!usage.has(rhi::TextureUsage::Sampled) || m_bindless.has_texture_space());
    }

    void VulkanDevice::release_retired(u64 finished_frame) noexcept {
        const VolkDeviceTable&       vk        = m_context.get_table();
        const VkDevice               device    = m_context.get_device();
        const VkAllocationCallbacks* callbacks = m_context.get_callbacks();
        m_retired_views.release(finished_frame, [&](const RetiredView& view) {
            m_bindless.remove_texture(view.sampled_index);
            destroy_native(view.native);
        });
        m_retired_textures.release(finished_frame, [&](const RetiredTexture& texture) {
            vmaDestroyImage(m_context.get_memory(), texture.handle, texture.allocation);
            m_memory_used[static_cast<usize>(rhi::MemoryKind::GpuOnly)] -= texture.charge;
        });
        m_retired_buffers.release(finished_frame, [&](const RetiredBuffer& buffer) {
            vmaDestroyBuffer(m_context.get_memory(), buffer.handle, buffer.allocation);
            m_memory_used[static_cast<usize>(buffer.memory)] -= buffer.charge;
        });
        m_retired_samplers.release(finished_frame, [&](const RetiredSampler& sampler) {
            m_bindless.remove_sampler(sampler.index);
            vk.vkDestroySampler(device, sampler.handle, callbacks);
        });
        const auto destroy_pipeline = [&](VkPipeline pipeline) { vk.vkDestroyPipeline(device, pipeline, callbacks); };
        m_retired_graphics_pipelines.release(finished_frame, destroy_pipeline);
        m_retired_compute_pipelines.release(finished_frame, destroy_pipeline);
    }

    Status VulkanDevice::check_shader(const rhi::ShaderDesc& desc) noexcept {
        if (desc.stage == rhi::ShaderStage::Mesh && !get_caps().has_mesh_shaders) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "The GPU does not support mesh shader '{}'", desc.name.view());
            return StatusCode::Unsupported;
        }

        const bool writes = std::ranges::any_of(desc.layout.bindings, [](const rhi::ShaderBinding& binding) {
            return binding.type == rhi::BindingType::WritableTexture
                   || binding.type == rhi::BindingType::WritableBuffer;
        });
        if (desc.stage == rhi::ShaderStage::Vertex && writes && !m_context.get_adapter().has_vertex_writes) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "The GPU does not support writes in vertex shader '{}'", desc.name.view());
            return StatusCode::Unsupported;
        }

        u32 magic = 0;
        if (desc.code.size() >= sizeof(magic)) {
            std::memcpy(&magic, desc.code.data(), sizeof(magic));
        }

        if (magic != SPIRV_MAGIC || desc.code.size() % sizeof(u32) != 0
            || desc.entry_point.size() > VulkanShader::MAX_ENTRY_POINT_SIZE) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "Shader '{}' has no SPIR-V code or a too long entry point", desc.name.view());
            return StatusCode::InvalidArgument;
        }

        return StatusCode::Ok;
    }

    Result<VkShaderModule> VulkanDevice::create_shader_module(const rhi::ShaderDesc& desc) noexcept {
        VkShaderModuleCreateInfo info{};
        info.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = desc.code.size();
        info.pCode    = reinterpret_cast<const u32*>(desc.code.data());

        Array<u32> aligned(m_allocator);
        if (reinterpret_cast<uptr>(desc.code.data()) % alignof(u32) != 0) {
            const usize count = desc.code.size() / sizeof(u32);
            if (const Status status = aligned.try_reserve(count, WG_ALLOC_META("vulkan shader")); !status) {
                return status;
            }

            for (usize i = 0; i < count; ++i) {
                std::memcpy(&aligned.push_back(0), desc.code.data() + i * sizeof(u32), sizeof(u32));
            }

            info.pCode = aligned.data();
        }

        VkShaderModule handle = VK_NULL_HANDLE;
        const Status   status = m_context.check(
            m_context.get_table()
                .vkCreateShaderModule(m_context.get_device(), &info, m_context.get_callbacks(), &handle),
            "create a shader"
        );
        if (!status) {
            return status;
        }

        return handle;
    }

    Status VulkanDevice::check_pipeline(const rhi::GraphicsPipelineDesc& desc) noexcept {
        const VulkanAdapter& adapter      = m_context.get_adapter();
        bool                 is_supported = (desc.fill_mode != rhi::FillMode::Wireframe || adapter.has_wireframe)
                                            && (desc.depth_bias.clamp == 0.0f || adapter.has_depth_bias_clamp)
                                            && (desc.depth_format == rhi::Format::Undefined
                                                || supports_format(desc.depth_format, rhi::TextureUsage::DepthStencil));
        for (const rhi::ColorTargetDesc& target : desc.color_targets) {
            const VkFormatFeatureFlags features = m_format_features[static_cast<usize>(target.format)];
            is_supported =
                is_supported && supports_format(target.format, rhi::TextureUsage::RenderTarget)
                && (!target.blend.is_enabled || (features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT) != 0);
            if (!adapter.has_independent_blend) {
                const VkPipelineColorBlendAttachmentState first  = to_native_blend(desc.color_targets[0]);
                const VkPipelineColorBlendAttachmentState second = to_native_blend(target);
                is_supported = is_supported && std::memcmp(&first, &second, sizeof(first)) == 0;
            }
        }

        if (!is_supported) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "The GPU does not support graphics pipeline '{}'", desc.name.view());
            return StatusCode::Unsupported;
        }

        return StatusCode::Ok;
    }

    Status VulkanDevice::create_semaphore(VkSemaphore& semaphore, const void* next) noexcept {
        VkSemaphoreCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        info.pNext = next;
        return m_context.check(
            m_context.get_table()
                .vkCreateSemaphore(m_context.get_device(), &info, m_context.get_callbacks(), &semaphore),
            "create a semaphore"
        );
    }

    Status VulkanDevice::create_surface(VulkanSwapchain& swapchain) noexcept {
        WG_TRY(m_context.check(
            rhi_vulkan::create_surface(
                m_context.get_instance(),
                swapchain.surface_desc,
                m_context.get_callbacks(),
                swapchain.surface
            ),
            "create a surface"
        ));

        VkBool32 can_present = VK_FALSE;
        WG_TRY(m_context.check(
            m_context.get_instance_table().vkGetPhysicalDeviceSurfaceSupportKHR(
                m_context.get_adapter().handle,
                m_context.get_family(rhi::QueueType::Graphics),
                swapchain.surface,
                &can_present
            ),
            "query presentation support"
        ));
        if (!can_present) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "The GPU cannot present to window '{}'", swapchain.name.view());
            return StatusCode::Unsupported;
        }

        return StatusCode::Ok;
    }

    Status VulkanDevice::check_surface(VulkanSwapchain& swapchain, VkResult result, StringView operation) noexcept {
        if (result != VK_ERROR_SURFACE_LOST_KHR) {
            return m_context.check(result, operation);
        }

        if (!swapchain.is_surface_lost) {
            WG_LOG_WARNING(LOG_RHI_VULKAN, "The surface of window '{}' is lost", swapchain.name.view());
        }

        swapchain.is_surface_lost = true;
        swapchain.is_outdated     = true;
        return StatusCode::SystemError;
    }

    Status VulkanDevice::wait_for_swapchain(VulkanSwapchain& swapchain) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        const VolkDeviceTable& vk    = m_context.get_table();
        const VkQueue          queue = m_context.get_queue(rhi::QueueType::Graphics);
        const std::lock_guard  lock(m_context.get_queue_mutex());
        if (swapchain.pending_wait != VK_NULL_HANDLE) {
            // A failed submission left the semaphore signaled. Wait for it, so that it can be used again.
            const VkSemaphoreSubmitInfo wait =
                make_semaphore_info(swapchain.pending_wait, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
            VkSubmitInfo2 info{};
            info.sType                  = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
            info.waitSemaphoreInfoCount = 1;
            info.pWaitSemaphoreInfos    = &wait;
            WG_TRY(m_context.check(vk.vkQueueSubmit2(queue, 1, &info, VK_NULL_HANDLE), "release an acquired image"));
            swapchain.pending_wait = VK_NULL_HANDLE;
        }

        return m_context.check(vk.vkQueueWaitIdle(queue), "wait for the swapchain");
    }

    Status VulkanDevice::create_images(VulkanSwapchain& swapchain, u32 width, u32 height) noexcept {
        const VolkInstanceTable& instance = m_context.get_instance_table();
        const VkPhysicalDevice   adapter  = m_context.get_adapter().handle;
        VkSurfaceCapabilitiesKHR surface{};
        WG_TRY(check_surface(
            swapchain,
            instance.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(adapter, swapchain.surface, &surface),
            "query the surface"
        ));

        constexpr u32                               MAX_FORMATS = 64;
        std::array<VkSurfaceFormatKHR, MAX_FORMATS> formats{};
        u32                                         format_count = MAX_FORMATS;
        std::array<VkPresentModeKHR, 16>            modes{};
        auto                                        mode_count = static_cast<u32>(modes.size());
        WG_TRY(check_surface(
            swapchain,
            instance.vkGetPhysicalDeviceSurfaceFormatsKHR(adapter, swapchain.surface, &format_count, formats.data()),
            "query surface formats"
        ));
        WG_TRY(check_surface(
            swapchain,
            instance.vkGetPhysicalDeviceSurfacePresentModesKHR(adapter, swapchain.surface, &mode_count, modes.data()),
            "query present modes"
        ));

        rhi::Format format = rhi::Format::Undefined;
        for (const rhi::Format candidate : {rhi::Format::Bgra8UnormSrgb, rhi::Format::Rgba8UnormSrgb}) {
            const bool is_available = std::ranges::any_of(
                formats.data(),
                formats.data() + format_count,
                [&](const VkSurfaceFormatKHR& entry) {
                    return entry.format == to_vulkan(candidate)
                           && entry.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
                }
            );
            if (is_available && format == rhi::Format::Undefined) {
                format = candidate;
            }
        }

        if (format == rhi::Format::Undefined) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "Window '{}' has no sRGB format", swapchain.name.view());
            return StatusCode::Unsupported;
        }

        // The surface dictates its size unless the window follows the swapchain.
        VkExtent2D extent = surface.currentExtent;
        if (extent.width == std::numeric_limits<u32>::max()) {
            extent.width  = std::clamp(width, surface.minImageExtent.width, surface.maxImageExtent.width);
            extent.height = std::clamp(height, surface.minImageExtent.height, surface.maxImageExtent.height);
        }

        const bool has_mode =
            std::ranges::count(modes.data(), modes.data() + mode_count, to_vulkan(swapchain.requested_mode)) != 0;
        swapchain.info = {
            .format       = format,
            .width        = extent.width,
            .height       = extent.height,
            .present_mode = has_mode ? swapchain.requested_mode : rhi::PresentMode::VSync,
        };

        const VolkDeviceTable&       vk        = m_context.get_table();
        const VkDevice               device    = m_context.get_device();
        const VkAllocationCallbacks* callbacks = m_context.get_callbacks();
        {
            const std::lock_guard lock(m_mutex);
            remove_images(swapchain);
        }

        if (extent.width == 0 || extent.height == 0) {
            vk.vkDestroySwapchainKHR(device, swapchain.handle, callbacks);
            swapchain.handle = VK_NULL_HANDLE;
            return StatusCode::Ok;
        }

        Flags<rhi::TextureUsage> usage = rhi::TextureUsage::RenderTarget;
        if ((surface.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0) {
            usage = usage | rhi::TextureUsage::CopyDestination;
        }

        const u32 max_images = surface.maxImageCount == 0 ? u32{VulkanSwapchain::MAX_IMAGES} : surface.maxImageCount;
        VkSwapchainCreateInfoKHR info{};
        info.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        info.surface          = swapchain.surface;
        info.minImageCount    = std::min(surface.minImageCount + 1, max_images);
        info.imageFormat      = to_vulkan(format);
        info.imageColorSpace  = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        info.imageExtent      = extent;
        info.imageArrayLayers = 1;
        info.imageUsage       = to_vulkan(usage);
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.preTransform     = surface.currentTransform;
        info.compositeAlpha   = (surface.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0
                                    ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                    : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        info.presentMode      = to_vulkan(swapchain.info.present_mode);
        info.clipped          = VK_TRUE;
        info.oldSwapchain     = swapchain.handle;

        VkSwapchainKHR handle = VK_NULL_HANDLE;
        const Status   status =
            check_surface(swapchain, vk.vkCreateSwapchainKHR(device, &info, callbacks, &handle), "create a swapchain");
        vk.vkDestroySwapchainKHR(device, swapchain.handle, callbacks);
        swapchain.handle = handle;
        WG_TRY(status);
        m_context.set_name(VK_OBJECT_TYPE_SWAPCHAIN_KHR, to_object(handle), swapchain.name.view());

        const Status images = add_images(swapchain, usage);
        if (!images) {
            const std::lock_guard lock(m_mutex);
            remove_images(swapchain);
            vk.vkDestroySwapchainKHR(device, swapchain.handle, callbacks);
            swapchain.handle = VK_NULL_HANDLE;
        }

        return images;
    }

    Status VulkanDevice::add_images(VulkanSwapchain& swapchain, Flags<rhi::TextureUsage> usage) noexcept {
        std::array<VkImage, VulkanSwapchain::MAX_IMAGES> images{};
        auto                                             count = static_cast<u32>(images.size());
        const VkResult                                   result =
            m_context.get_table()
                .vkGetSwapchainImagesKHR(m_context.get_device(), swapchain.handle, &count, images.data());
        if (result == VK_INCOMPLETE) {
            return StatusCode::OutOfCapacity;
        }

        WG_TRY(m_context.check(result, "read swapchain images"));
        for (u32 i = 0; i < count; ++i) {
            const VulkanTexture texture{
                .name = swapchain.name,
                .desc =
                    {
                        .format = swapchain.info.format,
                        .extent = {.width = swapchain.info.width, .height = swapchain.info.height},
                        .usage  = usage,
                    },
                .handle       = images[i],
                .read_layout  = select_read_layout(usage),
                .is_swapchain = true,
            };
            m_context.set_name(VK_OBJECT_TYPE_IMAGE, to_object(images[i]), swapchain.name.view());
            NativeViews views;
            WG_TRY(create_native_views(
                texture,
                rhi::TextureType::Texture2D,
                rhi::resolve({}, texture.desc),
                swapchain.name.view(),
                views
            ));
            {
                const std::lock_guard lock(m_mutex);
                if (m_textures.available() > m_retired_textures.size() && has_view_space(usage)) {
                    swapchain.images.push_back(add_texture(texture, views));
                    views = {};
                }
            }

            if (views.target != VK_NULL_HANDLE) {
                destroy_native(views);
                return StatusCode::OutOfCapacity;
            }

            WG_TRY(create_semaphore(swapchain.present_semaphores.push_back(VK_NULL_HANDLE)));
        }

        return StatusCode::Ok;
    }

    void VulkanDevice::remove_images(VulkanSwapchain& swapchain) noexcept {
        for (const rhi::TextureHandle texture : swapchain.images) {
            for (rhi::TextureViewHandle view = m_textures.get(texture).first_view; view;) {
                const VulkanTextureView&     current = m_views.get(view);
                const rhi::TextureViewHandle next    = current.next;
                destroy_native(current.native);
                m_views.destroy(view);
                view = next;
            }

            m_textures.destroy(texture);
        }

        for (const VkSemaphore semaphore : swapchain.present_semaphores) {
            m_context.get_table().vkDestroySemaphore(m_context.get_device(), semaphore, m_context.get_callbacks());
        }

        swapchain.images.clear();
        swapchain.present_semaphores.clear();
    }

    void VulkanDevice::destroy_native(VulkanSwapchain& swapchain) noexcept {
        const VolkDeviceTable&       vk        = m_context.get_table();
        const VkDevice               device    = m_context.get_device();
        const VkAllocationCallbacks* callbacks = m_context.get_callbacks();
        destroy_surface(swapchain);
        for (VkSemaphore& semaphore : swapchain.acquire_semaphores) {
            vk.vkDestroySemaphore(device, semaphore, callbacks);
            semaphore = VK_NULL_HANDLE;
        }
    }

    void VulkanDevice::destroy_surface(VulkanSwapchain& swapchain) noexcept {
        const VolkDeviceTable&       vk        = m_context.get_table();
        const VkDevice               device    = m_context.get_device();
        const VkAllocationCallbacks* callbacks = m_context.get_callbacks();
        remove_images(swapchain);
        if (swapchain.handle != VK_NULL_HANDLE) {
            vk.vkDestroySwapchainKHR(device, swapchain.handle, callbacks);
            swapchain.handle = VK_NULL_HANDLE;
        }

        if (swapchain.surface != VK_NULL_HANDLE) {
            m_context.get_instance_table().vkDestroySurfaceKHR(m_context.get_instance(), swapchain.surface, callbacks);
            swapchain.surface = VK_NULL_HANDLE;
        }
    }

    Status VulkanDevice::wait_for_frame(u32 frame_slot) noexcept {
        if (is_lost()) {
            return StatusCode::DeviceLost;
        }

        FixedArray<VkSemaphore, QUEUE_COUNT> semaphores;
        FixedArray<u64, QUEUE_COUNT>         values;
        for (u32 queue = 0; queue < QUEUE_COUNT; ++queue) {
            if (m_frame_values[frame_slot][queue] != 0) {
                semaphores.push_back(m_timelines[queue]);
                values.push_back(m_frame_values[frame_slot][queue]);
            }
        }

        if (semaphores.empty()) {
            return StatusCode::Ok;
        }

        WG_PROFILE_SCOPE("wait for gpu");
        VkSemaphoreWaitInfo info{};
        info.sType          = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        info.semaphoreCount = static_cast<u32>(semaphores.size());
        info.pSemaphores    = semaphores.data();
        info.pValues        = values.data();
        return m_context.check(
            m_context.get_table().vkWaitSemaphores(m_context.get_device(), &info, NO_TIMEOUT),
            "wait for a frame"
        );
    }

    void VulkanDevice::publish_notifications() noexcept {
        {
            const std::lock_guard lock(m_mutex);
            m_publishing.clear();
            usize kept = 0;
            for (const Notification& notification : m_notifications) {
                if (is_complete(notification.completion.point)) {
                    m_publishing.push_back(notification);
                } else {
                    m_notifications[kept++] = notification;
                }
            }

            while (m_notifications.size() > kept) {
                m_notifications.pop_back();
            }
        }

        const Status status = is_lost() ? StatusCode::DeviceLost : StatusCode::Ok;
        for (Notification& notification : m_publishing) {
            notification.completion.status = status;
            notification.queue->publish(notification.completion);
        }
    }

    void VulkanDevice::complete_stats() noexcept {
#if WG_ENABLE_STATS
        rhi::DeviceStats stats = m_frame_stats;
        m_frame_stats          = {};
        {
            const std::lock_guard lock(m_mutex);
            stats.memory           = {.used = m_memory_used, .budget = m_memory_budget};
            stats.sampled_textures = m_bindless.get_texture_count();
            stats.samplers         = m_bindless.get_sampler_count();
            stats.frame_data_used  = m_frame_used.load(std::memory_order_relaxed);
            m_stats                = stats;
        }

        rhi::report_stats(stats);
#endif
    }

} // namespace wmoge::rhi_vulkan
