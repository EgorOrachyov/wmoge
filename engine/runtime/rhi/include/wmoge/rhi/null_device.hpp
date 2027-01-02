// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/rhi/device.hpp>

namespace wmoge::rhi {

    /** @brief Configuration of the device without a GPU, registered by register_null_device. */
    struct NullDeviceDesc {
        DeviceDesc device;
        u64 lost_submission = 0; ///< Simulate a device loss at this submission, counted from one. Zero never does.
    };

} // namespace wmoge::rhi
