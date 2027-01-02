// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi_vulkan/export.hpp>

namespace wmoge::rhi {

    struct DeviceDesc;

} // namespace wmoge::rhi

namespace wmoge::rhi_vulkan {

    /** @brief Provide rhi::Device through Vulkan 1.3. Initialization fails on systems without a suitable GPU. */
    WG_RHI_VULKAN_API void register_services(di::ServiceRegistry& registry, const rhi::DeviceDesc& desc);

} // namespace wmoge::rhi_vulkan
