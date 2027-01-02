// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>

#include "vulkan_device_internal.hpp"

#include <wmoge/di/service_registry.hpp>
#include <wmoge/rhi/device.hpp>

namespace wmoge::rhi_vulkan {

    void register_services(di::ServiceRegistry& registry, const rhi::DeviceDesc& desc) {
        registry.bind<rhi::Device>().to<VulkanDevice>().with(desc.memory_domain).lifecycle(desc);
    }

} // namespace wmoge::rhi_vulkan
