// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_services.hpp>
#include <wmoge/debug_ui/debug_ui_services.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/render/frame_renderer.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/rhi_services.hpp>

namespace wmoge::render {

    void register_services(di::ServiceRegistry& registry, const RenderSystemDesc& desc) {
        registry.bind<RenderSystem>().to_self().with<Allocator, rhi::Device, rhi::Uploader>().lifecycle(desc);
    }

    void register_frame_renderer(di::ServiceRegistry& registry, const FrameRendererDesc& desc) {
        registry.bind<FrameRenderer>()
            .to_self()
            .with<
                Allocator,
                rhi::Device,
                rhi::Uploader,
                RenderSystem,
                asset::AssetSystem,
                jobs::JobRegistry
#if WG_ENABLE_NON_RETAIL
                ,
                di::Maybe<debug_ui::DebugMenu>
#endif
                >()
            .lifecycle(desc);
    }

} // namespace wmoge::render
