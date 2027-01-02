// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_context_internal.hpp"

#include "vulkan_log_internal.hpp"
#include "vulkan_surface_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <mutex>

namespace wmoge::rhi_vulkan {

    namespace {

        constexpr const char* VALIDATION_LAYER = "VK_LAYER_KHRONOS_validation";

        /** @brief volk keeps the loader functions in globals, which all devices of the process share. */
        constinit std::mutex g_loader_mutex;
        constinit u32        g_loader_users = 0;

        [[maybe_unused]] constexpr u32 FIRST_LAYER_WITH_MESH_SHADERS = VK_MAKE_API_VERSION(0, 1, 3, 226);

        [[nodiscard]] rhi::AdapterType to_adapter_type(VkPhysicalDeviceType type) noexcept {
            switch (type) {
                case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
                    return rhi::AdapterType::Discrete;
                case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
                    return rhi::AdapterType::Integrated;
                case VK_PHYSICAL_DEVICE_TYPE_CPU:
                    return rhi::AdapterType::Software;
                default:
                    return rhi::AdapterType::Virtual;
            }
        }

        /** @brief Return whether only layers before 1.3.226 report this message. */
        [[nodiscard]] bool is_known_false_error(StringView id, StringView text) noexcept {
            // They compare a pipeline with one of an earlier render pass, although the rules apply within one pass.
            if (id == "VUID-vkCmdBindPipeline-pipeline-06195" || id == "VUID-vkCmdBindPipeline-pipeline-06196"
                || id == "VUID-vkCmdBindPipeline-pipeline-06197") {
                return true;
            }

            // They assume that a draw reads all bindless textures, then wonder about the next write to any of them.
            const auto contains = [&](StringView part) { return text.find(part) != StringView::npos; };
            return contains("SYNC-HAZARD")
                   && (contains("[bindless tables]")
                       || contains("prior_usage: SYNC_FRAGMENT_SHADER_SHADER_STORAGE_READ")
                       || contains("prior_usage: SYNC_COMPUTE_SHADER_SHADER_STORAGE_READ"));
        }

        /** @brief Log records are short, so long validation messages take several of them. */
        VkBool32 VKAPI_PTR log_message(
            VkDebugUtilsMessageSeverityFlagBitsEXT severity,
            VkDebugUtilsMessageTypeFlagsEXT,
            const VkDebugUtilsMessengerCallbackDataEXT* data,
            void*                                       has_old_layer
        ) {
            constexpr usize MAX_PART_SIZE = 480;
            StringView      text          = data->pMessage ? data->pMessage : "";
            if (has_old_layer != nullptr
                && is_known_false_error(data->pMessageIdName ? data->pMessageIdName : "", text)) {
                return VK_FALSE;
            }

            while (!text.empty()) {
                const StringView part = text.substr(0, MAX_PART_SIZE);
                if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
                    WG_LOG_ERROR(LOG_RHI_VULKAN, "{}", part);
                } else {
                    WG_LOG_WARNING(LOG_RHI_VULKAN, "{}", part);
                }

                text.remove_prefix(part.size());
            }

            return VK_FALSE;
        }

        /** @brief Terminated copy of a view, shortened if necessary. */
        [[nodiscard]] FixedString<255> to_native_string(StringView text) noexcept {
            return FixedString<255>(text.substr(0, 255));
        }

    } // namespace

    Status VulkanContext::initialize(const rhi::DeviceDesc& desc) noexcept {
        {
            const std::lock_guard lock(g_loader_mutex);
            if (g_loader_users == 0 && volkInitialize() != VK_SUCCESS) {
                WG_LOG_ERROR(LOG_RHI_VULKAN, "The Vulkan loader is missing. Install a graphics driver with Vulkan 1.3");
                return StatusCode::Unsupported;
            }

            ++g_loader_users;
            m_is_loaded = true;
        }

        if (volkGetInstanceVersion() < VK_API_VERSION_1_3) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "The Vulkan loader is older than version 1.3. Update the graphics driver");
            return StatusCode::Unsupported;
        }

        WG_TRY(create_instance(desc));
        const Result<VulkanAdapter> adapter =
            select_adapter(m_instance_table, m_instance, desc, m_allows_mesh_shaders, m_allocator);
        WG_TRY(adapter.status());
        m_adapter = adapter.value();
        fill_caps();
        WG_TRY(create_device(desc));
        return create_memory();
    }

    void VulkanContext::shutdown() noexcept {
        if (m_memory != VK_NULL_HANDLE) {
            vmaDestroyAllocator(m_memory);
            m_memory = VK_NULL_HANDLE;
        }

        if (m_device != VK_NULL_HANDLE) {
            m_table.vkDestroyDevice(m_device, get_callbacks());
            m_device = VK_NULL_HANDLE;
        }

        if (m_messenger != VK_NULL_HANDLE) {
            m_instance_table.vkDestroyDebugUtilsMessengerEXT(m_instance, m_messenger, get_callbacks());
            m_messenger = VK_NULL_HANDLE;
        }

        if (m_instance != VK_NULL_HANDLE) {
            m_instance_table.vkDestroyInstance(m_instance, get_callbacks());
            m_instance = VK_NULL_HANDLE;
        }

        if (m_is_loaded) {
            const std::lock_guard lock(g_loader_mutex);
            if (--g_loader_users == 0) {
                volkFinalize();
            }

            m_is_loaded = false;
        }
    }

    u64 VulkanContext::read_memory_budget(u64 frame) noexcept {
        // Without this call, VMA asks the driver only after many allocations.
        vmaSetCurrentFrameIndex(m_memory, static_cast<u32>(frame));

        const VkPhysicalDeviceMemoryProperties* properties = nullptr;
        vmaGetMemoryProperties(m_memory, &properties);
        std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> budgets{};
        vmaGetHeapBudgets(m_memory, budgets.data());

        u64 result = 0;
        for (u32 heap = 0; heap < properties->memoryHeapCount; ++heap) {
            if ((properties->memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
                result += budgets[heap].budget;
            }
        }

        return result;
    }

    Status VulkanContext::check(VkResult result, StringView operation) noexcept {
        if (result >= 0) {
            return StatusCode::Ok;
        }

        switch (result) {
            case VK_ERROR_DEVICE_LOST:
                if (!m_is_lost.exchange(true, std::memory_order_acq_rel)) {
                    WG_LOG_ERROR(LOG_RHI_VULKAN, "The device is lost: noticed while trying to {}", operation);
                }

                return StatusCode::DeviceLost;
            case VK_ERROR_OUT_OF_HOST_MEMORY:
            case VK_ERROR_OUT_OF_DEVICE_MEMORY:
                return StatusCode::OutOfMemory;
            case VK_ERROR_FORMAT_NOT_SUPPORTED:
            case VK_ERROR_FEATURE_NOT_PRESENT:
            case VK_ERROR_EXTENSION_NOT_PRESENT:
            case VK_ERROR_INCOMPATIBLE_DRIVER:
                WG_LOG_ERROR(
                    LOG_RHI_VULKAN,
                    "Unsupported request to {}: Vulkan error {}",
                    operation,
                    static_cast<i32>(result)
                );
                return StatusCode::Unsupported;
            default:
                WG_LOG_ERROR(LOG_RHI_VULKAN, "Failed to {}: Vulkan error {}", operation, static_cast<i32>(result));
                return StatusCode::SystemError;
        }
    }

    void VulkanContext::set_name(
        [[maybe_unused]] VkObjectType type,
        [[maybe_unused]] u64          object,
        [[maybe_unused]] StringView   name
    ) const noexcept {
#if WG_ENABLE_NON_RETAIL
        if (!m_has_debug_utils || name.empty() || object == 0) {
            return;
        }

        const FixedString<255>              text = to_native_string(name);
        const VkDebugUtilsObjectNameInfoEXT info{
            .sType        = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT,
            .pNext        = nullptr,
            .objectType   = type,
            .objectHandle = object,
            .pObjectName  = text.c_str(),
        };
        m_instance_table.vkSetDebugUtilsObjectNameEXT(m_device, &info);
#endif
    }

    void VulkanContext::begin_label(VkCommandBuffer command_buffer, StringView name) const noexcept {
        if (m_has_debug_utils) {
            const FixedString<255>     text = to_native_string(name);
            const VkDebugUtilsLabelEXT label{
                .sType      = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,
                .pNext      = nullptr,
                .pLabelName = text.c_str(),
                .color      = {},
            };
            m_instance_table.vkCmdBeginDebugUtilsLabelEXT(command_buffer, &label);
        }
    }

    void VulkanContext::end_label(VkCommandBuffer command_buffer) const noexcept {
        if (m_has_debug_utils) {
            m_instance_table.vkCmdEndDebugUtilsLabelEXT(command_buffer);
        }
    }

    u32 VulkanContext::read_layer_version() noexcept {
        u32 count = 0;
        if (vkEnumerateInstanceLayerProperties(&count, nullptr) < 0) {
            return 0;
        }

        Array<VkLayerProperties> layers(m_allocator);
        if (!layers.try_reserve(count, WG_ALLOC_META("vulkan instance query"))) {
            return 0;
        }

        for (u32 i = 0; i < count; ++i) {
            layers.push_back(VkLayerProperties{});
        }

        if (vkEnumerateInstanceLayerProperties(&count, layers.data()) < 0) {
            return 0;
        }

        for (const VkLayerProperties& layer : layers) {
            if (StringView(layer.layerName) == VALIDATION_LAYER) {
                return layer.specVersion;
            }
        }

        return 0;
    }

    Status VulkanContext::create_instance(const rhi::DeviceDesc& desc) noexcept {
        constexpr usize MAX_EXTENSIONS = 16;

        // One list for the loader and one for the layer, which provides the validation settings itself.
        Array<VkExtensionProperties> available(m_allocator);
        const auto                   enumerate = [&](const char* layer) -> Status {
            u32 count = 0;
            if (vkEnumerateInstanceExtensionProperties(layer, &count, nullptr) < 0) {
                return StatusCode::SystemError;
            }

            available.clear();
            WG_TRY(available.try_reserve(count, WG_ALLOC_META("vulkan instance query")));
            for (u32 i = 0; i < count; ++i) {
                available.push_back(VkExtensionProperties{});
            }

            return vkEnumerateInstanceExtensionProperties(layer, &count, available.data()) < 0 ? StatusCode::SystemError
                                                                                               : StatusCode::Ok;
        };
        const auto has = [&](StringView name) {
            return std::ranges::any_of(available, [&](const VkExtensionProperties& extension) {
                return StringView(extension.extensionName) == name;
            });
        };

        [[maybe_unused]] bool validates          = false;
        bool                  has_layer_settings = false;
#if WG_ENABLE_VALIDATION
        if (desc.enables_validation) {
            const u32 version  = read_layer_version();
            validates          = version != 0 && enumerate(VALIDATION_LAYER).is_ok();
            has_layer_settings = validates && has(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
            if (!validates) {
                WG_LOG_WARNING(LOG_RHI_VULKAN, "Validation is off, because the layer {} is missing", VALIDATION_LAYER);
            }

            // Older layers misinterpret the extension, report false errors and can crash.
            m_allows_mesh_shaders = !validates || version >= FIRST_LAYER_WITH_MESH_SHADERS;
            if (!m_allows_mesh_shaders) {
                WG_LOG_INFO(LOG_RHI_VULKAN, "Mesh shaders are off, because the validation layer is too old for them");
            }
        }
#endif

        WG_TRY(enumerate(nullptr));
        FixedArray<const char*, MAX_EXTENSIONS> extensions;
        VkInstanceCreateFlags                   flags = 0;
        if (desc.needs_presentation) {
            if (!has(VK_KHR_SURFACE_EXTENSION_NAME)) {
                WG_LOG_ERROR(LOG_RHI_VULKAN, "The Vulkan driver cannot present to windows");
                return StatusCode::Unsupported;
            }

            extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
            for (const char* const extension : get_surface_extensions()) {
                if (has(extension)) {
                    extensions.push_back(extension);
                }
            }
        }

#if WG_ENABLE_NON_RETAIL
        m_has_debug_utils = has(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        if (m_has_debug_utils) {
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }
#endif
        if (has(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
            extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
            flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
        }

        if (has_layer_settings) {
            extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        }

        constexpr VkValidationFeatureEnableEXT ENABLED[] = {
            VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT,
        };
        const VkValidationFeaturesEXT validation{
            .sType                          = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT,
            .pNext                          = nullptr,
            .enabledValidationFeatureCount  = 1,
            .pEnabledValidationFeatures     = ENABLED,
            .disabledValidationFeatureCount = 0,
            .pDisabledValidationFeatures    = nullptr,
        };
        const VkDebugUtilsMessengerCreateInfoEXT messenger{
            .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
            .pNext = has_layer_settings ? &validation : nullptr,
            .flags = 0,
            .messageSeverity =
                VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
            .messageType     = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT,
            .pfnUserCallback = log_message,
            .pUserData       = m_allows_mesh_shaders ? nullptr : this, // Only old layers turn them off.
        };
        const bool listens = m_has_debug_utils && validates;

        const VkApplicationInfo application{
            .sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO,
            .pNext              = nullptr,
            .pApplicationName   = nullptr,
            .applicationVersion = 0,
            .pEngineName        = "WMOGE",
            .engineVersion      = 0,
            .apiVersion         = VK_API_VERSION_1_3,
        };
        const void*                next = has_layer_settings ? &validation : nullptr;
        const VkInstanceCreateInfo info{
            .sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
            .pNext                   = listens ? &messenger : next,
            .flags                   = flags,
            .pApplicationInfo        = &application,
            .enabledLayerCount       = validates ? 1u : 0u,
            .ppEnabledLayerNames     = &VALIDATION_LAYER,
            .enabledExtensionCount   = static_cast<u32>(extensions.size()),
            .ppEnabledExtensionNames = extensions.data(),
        };
        const VkResult result = vkCreateInstance(&info, get_callbacks(), &m_instance);
        if (result == VK_ERROR_INCOMPATIBLE_DRIVER) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "No graphics driver supports Vulkan. Install or update it");
            return StatusCode::Unsupported;
        }

        WG_TRY(check(result, "create the instance"));
        volkLoadInstanceTable(&m_instance_table, m_instance);
        if (!listens) {
            return StatusCode::Ok;
        }

        VkDebugUtilsMessengerCreateInfoEXT permanent = messenger;
        permanent.pNext                              = nullptr;
        return check(
            m_instance_table.vkCreateDebugUtilsMessengerEXT(m_instance, &permanent, get_callbacks(), &m_messenger),
            "receive validation messages"
        );
    }

    Status VulkanContext::create_device(const rhi::DeviceDesc& desc) noexcept {
        FixedArray<const char*, 4> extensions;
        if (desc.needs_presentation) {
            extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        }

        if (m_adapter.has_memory_budget) {
            extensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
        }

        if (m_adapter.has_mesh_shaders) {
            extensions.push_back(VK_EXT_MESH_SHADER_EXTENSION_NAME);
        }

        if (m_adapter.has_portability) {
            extensions.push_back("VK_KHR_portability_subset");
        }

        const auto                to_bool = [](bool value) -> VkBool32 { return value ? VK_TRUE : VK_FALSE; };
        FeatureChain              features(m_adapter.has_mesh_shaders);
        VkPhysicalDeviceFeatures& base                                  = features.base.features;
        base.multiDrawIndirect                                          = VK_TRUE;
        base.drawIndirectFirstInstance                                  = VK_TRUE;
        base.samplerAnisotropy                                          = VK_TRUE;
        base.textureCompressionBC                                       = VK_TRUE;
        base.fragmentStoresAndAtomics                                   = VK_TRUE;
        base.vertexPipelineStoresAndAtomics                             = to_bool(m_adapter.has_vertex_writes);
        base.imageCubeArray                                             = to_bool(m_adapter.has_cube_arrays);
        base.fillModeNonSolid                                           = to_bool(m_adapter.has_wireframe);
        base.depthBiasClamp                                             = to_bool(m_adapter.has_depth_bias_clamp);
        base.independentBlend                                           = to_bool(m_adapter.has_independent_blend);
        base.shaderStorageImageReadWithoutFormat                        = to_bool(m_adapter.has_untyped_images);
        base.shaderStorageImageWriteWithoutFormat                       = to_bool(m_adapter.has_untyped_images);
        features.vulkan_11.shaderDrawParameters                         = VK_TRUE;
        features.vulkan_12.drawIndirectCount                            = VK_TRUE;
        features.vulkan_12.runtimeDescriptorArray                       = VK_TRUE;
        features.vulkan_12.descriptorBindingPartiallyBound              = VK_TRUE;
        features.vulkan_12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
        features.vulkan_12.descriptorBindingUpdateUnusedWhilePending    = VK_TRUE;
        features.vulkan_12.shaderSampledImageArrayNonUniformIndexing    = VK_TRUE;
        features.vulkan_12.scalarBlockLayout                            = VK_TRUE;
        features.vulkan_12.timelineSemaphore                            = VK_TRUE;
        features.vulkan_12.hostQueryReset                               = to_bool(m_adapter.has_query_reset);
        features.vulkan_13.dynamicRendering                             = VK_TRUE;
        features.vulkan_13.synchronization2                             = VK_TRUE;
        features.vulkan_13.maintenance4                                 = VK_TRUE;
        features.vulkan_13.shaderDemoteToHelperInvocation               = VK_TRUE;
        features.mesh.meshShader                                        = to_bool(m_adapter.has_mesh_shaders);

        const f32                                        priority = 1.0f;
        FixedArray<VkDeviceQueueCreateInfo, QUEUE_COUNT> queues;
        for (const u32 family : m_adapter.families) {
            const auto is_same = [family](const VkDeviceQueueCreateInfo& queue) {
                return queue.queueFamilyIndex == family;
            };
            if (std::ranges::none_of(queues, is_same)) {
                queues.push_back({
                    .sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                    .pNext            = nullptr,
                    .flags            = 0,
                    .queueFamilyIndex = family,
                    .queueCount       = 1,
                    .pQueuePriorities = &priority,
                });
            }
        }

        const VkDeviceCreateInfo info{
            .sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
            .pNext                   = &features.base,
            .flags                   = 0,
            .queueCreateInfoCount    = static_cast<u32>(queues.size()),
            .pQueueCreateInfos       = queues.data(),
            .enabledLayerCount       = 0,
            .ppEnabledLayerNames     = nullptr,
            .enabledExtensionCount   = static_cast<u32>(extensions.size()),
            .ppEnabledExtensionNames = extensions.data(),
            .pEnabledFeatures        = nullptr,
        };
        WG_TRY(check(
            m_instance_table.vkCreateDevice(m_adapter.handle, &info, get_callbacks(), &m_device),
            "create the device"
        ));

        {
            // volk resolves device functions through its global pointer.
            const std::lock_guard lock(g_loader_mutex);
            vkGetDeviceProcAddr = m_instance_table.vkGetDeviceProcAddr;
            volkLoadDeviceTable(&m_table, m_device);
        }

        for (u32 queue = 0; queue < QUEUE_COUNT; ++queue) {
            m_table.vkGetDeviceQueue(m_device, m_adapter.families[queue], 0, &m_queues[queue]);
        }

        return StatusCode::Ok;
    }

    Status VulkanContext::create_memory() noexcept {
        VmaVulkanFunctions functions{};
        functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
        functions.vkGetDeviceProcAddr   = m_instance_table.vkGetDeviceProcAddr;

        VmaAllocatorCreateInfo info{};
        info.flags                = m_adapter.has_memory_budget ? VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT : 0u;
        info.physicalDevice       = m_adapter.handle;
        info.device               = m_device;
        info.pAllocationCallbacks = get_callbacks();
        info.pVulkanFunctions     = &functions;
        info.instance             = m_instance;
        info.vulkanApiVersion     = VK_API_VERSION_1_3;
        return check(vmaCreateAllocator(&info, &m_memory), "create the memory allocator");
    }

    void VulkanContext::fill_caps() noexcept {
        const VkPhysicalDeviceLimits& limits   = m_adapter.properties.limits;
        const u32                     graphics = m_adapter.families[0];
        m_caps.adapter_name.assign(StringView(m_adapter.properties.deviceName));
        u32 driver[3 + VK_UUID_SIZE / sizeof(u32)] = {
            m_adapter.properties.vendorID,
            m_adapter.properties.deviceID,
            m_adapter.properties.driverVersion,
        };
        std::memcpy(&driver[3], m_adapter.properties.pipelineCacheUUID, VK_UUID_SIZE);
        m_caps.driver_key            = compute_fingerprint(std::as_bytes(Span<const u32>(driver)));
        m_caps.adapter_type          = to_adapter_type(m_adapter.properties.deviceType);
        m_caps.has_compute_queue     = get_family(rhi::QueueType::Compute) != graphics;
        m_caps.has_transfer_queue    = get_family(rhi::QueueType::Transfer) != graphics;
        m_caps.has_mesh_shaders      = m_adapter.has_mesh_shaders;
        m_caps.max_texture_size_2d   = limits.maxImageDimension2D;
        m_caps.max_texture_size_3d   = limits.maxImageDimension3D;
        m_caps.max_texture_size_cube = limits.maxImageDimensionCube;
        m_caps.max_texture_layers    = limits.maxImageArrayLayers;
        m_caps.max_anisotropy        = static_cast<u32>(limits.maxSamplerAnisotropy);
        m_caps.max_dispatch_groups   = std::min(
            {limits.maxComputeWorkGroupCount[0], limits.maxComputeWorkGroupCount[1], limits.maxComputeWorkGroupCount[2]}
        );
        m_caps.max_mesh_groups  = m_adapter.max_mesh_groups;
        m_caps.max_draw_count   = limits.maxDrawIndirectCount;
        m_caps.max_buffer_size  = m_adapter.max_buffer_size;
        m_caps.max_buffer_range = limits.maxStorageBufferRange;
    }

    Status
    VulkanContext::begin_commands(rhi::QueueType queue, VkCommandPool& pool, VkCommandBuffer& command_buffer) noexcept {
        const VkCommandPoolCreateInfo pool_info{
            .sType            = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .pNext            = nullptr,
            .flags            = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
            .queueFamilyIndex = get_family(queue),
        };
        WG_TRY(
            check(m_table.vkCreateCommandPool(m_device, &pool_info, get_callbacks(), &pool), "create a command pool")
        );

        const VkCommandBufferAllocateInfo buffer_info{
            .sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .pNext              = nullptr,
            .commandPool        = pool,
            .level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        WG_TRY(check(
            m_table.vkAllocateCommandBuffers(m_device, &buffer_info, &command_buffer),
            "allocate a command buffer"
        ));

        const VkCommandBufferBeginInfo begin_info{
            .sType            = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext            = nullptr,
            .flags            = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        };
        return check(m_table.vkBeginCommandBuffer(command_buffer, &begin_info), "begin a command buffer");
    }

    Status VulkanContext::finish_commands(rhi::QueueType queue, VkCommandBuffer command_buffer) noexcept {
        WG_TRY(check(m_table.vkEndCommandBuffer(command_buffer), "end a command buffer"));
        const VkCommandBufferSubmitInfo buffer_info{
            .sType         = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
            .pNext         = nullptr,
            .commandBuffer = command_buffer,
            .deviceMask    = 0,
        };
        VkSubmitInfo2 submit{};
        submit.sType                  = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos    = &buffer_info;
        WG_TRY(check(m_table.vkQueueSubmit2(get_queue(queue), 1, &submit, VK_NULL_HANDLE), "submit work"));
        return check(m_table.vkQueueWaitIdle(get_queue(queue)), "wait for the queue");
    }

} // namespace wmoge::rhi_vulkan
