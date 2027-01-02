// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace rhi {
        class Device;
        class Uploader;
        struct NullDeviceDesc;
        struct UploaderDesc;
    } // namespace rhi

    template<>
    struct di::ServiceTraits<rhi::Device> {
        static constexpr StringView NAME = "rhi.device";
    };

    template<>
    struct di::ServiceTraits<rhi::Uploader> {
        static constexpr StringView NAME = "rhi.uploader";
    };

} // namespace wmoge

namespace wmoge::rhi {

    /** @brief Provide the device without a GPU. Backend plugins register the others. */
    WG_ENGINE_API void register_null_device(di::ServiceRegistry& registry, const NullDeviceDesc& desc);

    /** @brief Works with every registered device. */
    WG_ENGINE_API void register_uploader(di::ServiceRegistry& registry, const UploaderDesc& desc);

} // namespace wmoge::rhi
