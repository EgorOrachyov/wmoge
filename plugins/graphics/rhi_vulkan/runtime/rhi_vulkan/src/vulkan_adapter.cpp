// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_adapter_internal.hpp"

#include "vulkan_log_internal.hpp"
#include "vulkan_surface_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <new>

namespace wmoge::rhi_vulkan {

    namespace {

        constexpr u32 NO_FAMILY = VK_QUEUE_FAMILY_IGNORED;

        /** @brief Collects everything that a GPU lacks for one log message. */
        class MissingFeatures {
        public:
            void require(VkBool32 is_present, StringView name) noexcept {
                if (is_present) {
                    return;
                }

                if (!m_text.empty()) {
                    static_cast<void>(m_text.try_append(", "));
                }

                static_cast<void>(m_text.try_append(name));
            }

            [[nodiscard]] StringView view() const noexcept { return m_text; }

        private:
            FixedString<383> m_text;
        };

        /** @brief Read a list whose size the driver reports first. */
        template<typename T, typename Query>
        Status read_list(Array<T>& list, Query&& query) noexcept {
            for (;;) {
                u32 count = 0;
                if (query(&count, nullptr) < 0) {
                    return StatusCode::SystemError;
                }

                list.clear();
                WG_TRY(list.try_reserve(count, WG_ALLOC_META("vulkan adapter query")));
                for (u32 i = 0; i < count; ++i) {
                    list.push_back(T{});
                }

                const VkResult result = query(&count, list.data());
                if (result < 0) {
                    return StatusCode::SystemError;
                }

                while (list.size() > count) {
                    list.pop_back();
                }

                if (result != VK_INCOMPLETE) {
                    return StatusCode::Ok;
                }
            }
        }

        [[nodiscard]] bool has_extension(Span<const VkExtensionProperties> extensions, StringView name) noexcept {
            return std::ranges::any_of(extensions, [&](const VkExtensionProperties& extension) {
                return StringView(extension.extensionName) == name;
            });
        }

        [[nodiscard]] bool
        has_queues(const VkQueueFamilyProperties& family, VkQueueFlags wanted, VkQueueFlags excluded) noexcept {
            return family.queueCount != 0 && (family.queueFlags & wanted) == wanted
                   && (family.queueFlags & excluded) == 0;
        }

        /** @brief First family with the wanted capabilities and none of the excluded ones. */
        [[nodiscard]] u32
        find_family(Span<const VkQueueFamilyProperties> families, VkQueueFlags wanted, VkQueueFlags excluded) noexcept {
            const auto found = std::ranges::find_if(families, [&](const VkQueueFamilyProperties& family) {
                return has_queues(family, wanted, excluded);
            });
            return found == families.end() ? NO_FAMILY : static_cast<u32>(found - families.begin());
        }

        /** @brief Fill in the queue families. Without a suitable graphics family, that entry is NO_FAMILY. */
        void select_families(
            VulkanAdapter&                      adapter,
            Span<const VkQueueFamilyProperties> families,
            VkInstance                          instance,
            bool                                needs_presentation
        ) noexcept {
            u32 graphics = NO_FAMILY;
            for (u32 family = 0; family < families.size() && graphics == NO_FAMILY; ++family) {
                if (has_queues(families[family], VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT, 0)
                    && (!needs_presentation || can_present(instance, adapter.handle, family))) {
                    graphics = family;
                }
            }

            const u32 compute = find_family(families, VK_QUEUE_COMPUTE_BIT, VK_QUEUE_GRAPHICS_BIT);
            const u32 transfer =
                find_family(families, VK_QUEUE_TRANSFER_BIT, VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT);
            adapter.families = {
                graphics,
                compute == NO_FAMILY ? graphics : compute,
                transfer == NO_FAMILY ? graphics : transfer,
            };
            if (graphics != NO_FAMILY) {
                std::ranges::transform(adapter.families, adapter.timestamp_bits.begin(), [&](u32 family) {
                    return families[family].timestampValidBits;
                });
            }
        }

        void check_limits(
            MissingFeatures&                          missing,
            const rhi::ResourceLimits&                limits,
            const VkPhysicalDeviceLimits&             base,
            const VkPhysicalDeviceVulkan12Properties& properties
        ) noexcept {
            const u32 max_textures = std::min(
                properties.maxDescriptorSetUpdateAfterBindSampledImages,
                properties.maxPerStageDescriptorUpdateAfterBindSampledImages
            );
            const u32 max_samplers = std::min(
                properties.maxDescriptorSetUpdateAfterBindSamplers,
                properties.maxPerStageDescriptorUpdateAfterBindSamplers
            );
            missing.require(limits.sampled_textures <= max_textures, "enough bindless textures");
            missing.require(
                limits.samplers <= std::min(max_samplers, base.maxSamplerAllocationCount),
                "enough bindless samplers"
            );

            // Both tables share these limits. One stage also sees the other sets and the color targets.
            constexpr u64 OTHER_RESOURCES = rhi::RESOURCE_SET_COUNT * rhi::MAX_BINDINGS + rhi::MAX_COLOR_TARGETS;
            const u64     bindless        = u64{limits.sampled_textures} + limits.samplers;
            missing.require(
                bindless <= properties.maxUpdateAfterBindDescriptorsInAllPools
                    && bindless + OTHER_RESOURCES <= properties.maxPerStageUpdateAfterBindResources,
                "enough bindless resources in total"
            );
        }

        void check_features(MissingFeatures& missing, const FeatureChain& features) noexcept {
            const VkPhysicalDeviceFeatures& base = features.base.features;
            missing.require(base.multiDrawIndirect, "multiDrawIndirect");
            missing.require(base.drawIndirectFirstInstance, "drawIndirectFirstInstance");
            missing.require(base.samplerAnisotropy, "samplerAnisotropy");
            missing.require(base.textureCompressionBC, "textureCompressionBC");
            missing.require(base.fragmentStoresAndAtomics, "fragmentStoresAndAtomics");
            missing.require(features.vulkan_11.shaderDrawParameters, "shaderDrawParameters");

            const VkPhysicalDeviceVulkan12Features& v12 = features.vulkan_12;
            missing.require(v12.drawIndirectCount, "drawIndirectCount");
            missing.require(v12.runtimeDescriptorArray, "runtimeDescriptorArray");
            missing.require(v12.descriptorBindingPartiallyBound, "descriptorBindingPartiallyBound");
            missing.require(
                v12.descriptorBindingSampledImageUpdateAfterBind,
                "descriptorBindingSampledImageUpdateAfterBind"
            );
            missing.require(v12.descriptorBindingUpdateUnusedWhilePending, "descriptorBindingUpdateUnusedWhilePending");
            missing.require(v12.shaderSampledImageArrayNonUniformIndexing, "shaderSampledImageArrayNonUniformIndexing");
            missing.require(v12.scalarBlockLayout, "scalarBlockLayout");
            missing.require(v12.timelineSemaphore, "timelineSemaphore");

            const VkPhysicalDeviceVulkan13Features& v13 = features.vulkan_13;
            missing.require(v13.dynamicRendering, "dynamicRendering");
            missing.require(v13.synchronization2, "synchronization2");
            missing.require(v13.maintenance4, "maintenance4");
            missing.require(v13.shaderDemoteToHelperInvocation, "shaderDemoteToHelperInvocation");
        }

        /** @brief Return whether the GPU is suitable, and fill in what the device can use. */
        Result<bool> inspect(
            const VolkInstanceTable& table,
            VkInstance               instance,
            VkPhysicalDevice         handle,
            const rhi::DeviceDesc&   desc,
            bool                     allows_mesh_shaders,
            Allocator&               allocator,
            VulkanAdapter&           adapter
        ) noexcept {
            adapter        = {};
            adapter.handle = handle;
            table.vkGetPhysicalDeviceProperties(handle, &adapter.properties);

            MissingFeatures                   missing;
            [[maybe_unused]] const StringView name = adapter.properties.deviceName;
            if (adapter.properties.apiVersion < VK_API_VERSION_1_3) {
                WG_LOG_WARNING(LOG_RHI_VULKAN, "GPU '{}' is unsuitable. Missing: Vulkan 1.3", name);
                return false;
            }

            Array<VkExtensionProperties> extensions(allocator);
            WG_TRY(read_list(extensions, [&](u32* count, VkExtensionProperties* data) {
                return table.vkEnumerateDeviceExtensionProperties(handle, nullptr, count, data);
            }));
            const auto has = [&](StringView extension) { return has_extension(extensions.as_span(), extension); };
            missing.require(!desc.needs_presentation || has(VK_KHR_SWAPCHAIN_EXTENSION_NAME), "VK_KHR_swapchain");

            const bool   has_mesh_extension = allows_mesh_shaders && has(VK_EXT_MESH_SHADER_EXTENSION_NAME);
            FeatureChain features(has_mesh_extension);
            table.vkGetPhysicalDeviceFeatures2(handle, &features.base);
            check_features(missing, features);

            VkPhysicalDeviceMeshShaderPropertiesEXT mesh{};
            mesh.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT;
            VkPhysicalDeviceVulkan13Properties properties_13{};
            properties_13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES;
            properties_13.pNext = has_mesh_extension ? &mesh : nullptr;
            VkPhysicalDeviceVulkan12Properties properties_12{};
            properties_12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
            properties_12.pNext = &properties_13;
            VkPhysicalDeviceProperties2 properties{};
            properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
            properties.pNext = &properties_12;
            table.vkGetPhysicalDeviceProperties2(handle, &properties);
            check_limits(missing, desc.limits, adapter.properties.limits, properties_12);

            Array<VkQueueFamilyProperties> families(allocator);
            WG_TRY(read_list(families, [&](u32* count, VkQueueFamilyProperties* data) {
                table.vkGetPhysicalDeviceQueueFamilyProperties(handle, count, data);
                return VK_SUCCESS;
            }));
            select_families(adapter, families.as_span(), instance, desc.needs_presentation);
            missing.require(
                adapter.families[0] != NO_FAMILY,
                desc.needs_presentation ? "a graphics queue that can present" : "a graphics queue"
            );

            const VkPhysicalDeviceFeatures& base = features.base.features;
            adapter.max_buffer_size              = properties_13.maxBufferSize;
            adapter.has_mesh_shaders             = features.mesh.meshShader != VK_FALSE;
            adapter.has_memory_budget            = has(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
            adapter.has_portability              = has("VK_KHR_portability_subset");
            adapter.has_cube_arrays              = base.imageCubeArray != VK_FALSE;
            adapter.has_wireframe                = base.fillModeNonSolid != VK_FALSE;
            adapter.has_depth_bias_clamp         = base.depthBiasClamp != VK_FALSE;
            adapter.has_independent_blend        = base.independentBlend != VK_FALSE;
            adapter.has_untyped_images           = base.shaderStorageImageReadWithoutFormat != VK_FALSE
                                                   && base.shaderStorageImageWriteWithoutFormat != VK_FALSE;
            adapter.has_vertex_writes            = base.vertexPipelineStoresAndAtomics != VK_FALSE;
            adapter.has_query_reset              = features.vulkan_12.hostQueryReset != VK_FALSE;
            if (adapter.has_mesh_shaders) {
                adapter.max_mesh_groups = std::min(
                    {mesh.maxMeshWorkGroupTotalCount,
                     mesh.maxMeshWorkGroupCount[0],
                     mesh.maxMeshWorkGroupCount[1],
                     mesh.maxMeshWorkGroupCount[2]}
                );
            }

            if (!missing.view().empty()) {
                WG_LOG_WARNING(LOG_RHI_VULKAN, "GPU '{}' is unsuitable. Missing: {}", name, missing.view());
                return false;
            }

            return true;
        }

    } // namespace

    FeatureChain::FeatureChain(bool has_mesh_shaders) noexcept {
        base.sType      = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        base.pNext      = &vulkan_11;
        vulkan_11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
        vulkan_11.pNext = &vulkan_12;
        vulkan_12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        vulkan_12.pNext = &vulkan_13;
        vulkan_13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        vulkan_13.pNext = has_mesh_shaders ? &mesh : nullptr;
        mesh.sType      = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT;
    }

    Result<VulkanAdapter> select_adapter(
        const VolkInstanceTable& table,
        VkInstance               instance,
        const rhi::DeviceDesc&   desc,
        bool                     allows_mesh_shaders,
        Allocator&               allocator
    ) noexcept {
        Array<VkPhysicalDevice> handles(allocator);
        WG_TRY(read_list(handles, [&](u32* count, VkPhysicalDevice* data) {
            return table.vkEnumeratePhysicalDevices(instance, count, data);
        }));

        VulkanAdapter best;
        bool          is_best_named = false;
        for (const VkPhysicalDevice handle : handles) {
            VulkanAdapter      candidate;
            const Result<bool> is_suitable =
                inspect(table, instance, handle, desc, allows_mesh_shaders, allocator, candidate);
            if (!is_suitable) {
                WG_LOG_WARNING(
                    LOG_RHI_VULKAN,
                    "Skipping GPU '{}', because its properties are unavailable: {}",
                    StringView(candidate.properties.deviceName),
                    to_string(is_suitable.status().get_code())
                );
                continue;
            }

            if (!is_suitable.value() || is_best_named) {
                continue;
            }

            is_best_named =
                !desc.adapter_name.empty() && StringView(candidate.properties.deviceName) == desc.adapter_name;
            const bool is_better = candidate.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU
                                   && best.properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
            if (best.handle == VK_NULL_HANDLE || is_best_named || is_better) {
                best = candidate;
            }
        }

        if (best.handle == VK_NULL_HANDLE) {
            WG_LOG_ERROR(LOG_RHI_VULKAN, "None of {} GPUs supports the required Vulkan features", handles.size());
            return StatusCode::Unsupported;
        }

        if (!desc.adapter_name.empty() && !is_best_named) {
            WG_LOG_WARNING(
                LOG_RHI_VULKAN,
                "GPU '{}' is missing or unsuitable. Using '{}'",
                desc.adapter_name,
                StringView(best.properties.deviceName)
            );
        }

        return best;
    }

} // namespace wmoge::rhi_vulkan
