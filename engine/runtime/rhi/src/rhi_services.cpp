// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/rhi/rhi_services.hpp>

#include "null/null_device_internal.hpp"

#include <wmoge/di/service_registry.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/null_device.hpp>
#include <wmoge/rhi/uploader.hpp>

namespace wmoge::rhi {

    void register_null_device(di::ServiceRegistry& registry, const NullDeviceDesc& desc) {
        registry.bind<Device>().to<NullDevice>().with(desc.device.memory_domain).lifecycle(desc);
    }

    void register_uploader(di::ServiceRegistry& registry, const UploaderDesc& desc) {
        registry.bind<Uploader>().to_self().with<Device>(desc.memory_domain).lifecycle(desc);
    }

} // namespace wmoge::rhi
