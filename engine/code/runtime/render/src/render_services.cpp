// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/rhi_services.hpp>

namespace wmoge::render {

    void register_services(di::ServiceRegistry& registry, const RenderSystemDesc& desc) {
        registry.bind<RenderSystem>().to_self().with<Allocator, rhi::Device, rhi::Uploader>().lifecycle(desc);
    }

} // namespace wmoge::render
