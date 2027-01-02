// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace render {
        class FrameRenderer;
        class RenderSystem;
        struct FrameRendererDesc;
        struct RenderSystemDesc;
    } // namespace render

    template<>
    struct di::ServiceTraits<render::RenderSystem> {
        static constexpr StringView NAME = "render.render_system";
    };

    template<>
    struct di::ServiceTraits<render::FrameRenderer> {
        static constexpr StringView NAME = "render.frame_renderer";
    };

} // namespace wmoge

namespace wmoge::render {

    /** @brief Register the render system. Requires `rhi::Device`, `rhi::Uploader` and an allocator. */
    WG_ENGINE_API void register_services(di::ServiceRegistry& registry, const RenderSystemDesc& desc);

    /** @brief Register the rendering jobs of a frame. Requires also the assets and `jobs::JobRegistry`. */
    WG_ENGINE_API void register_frame_renderer(di::ServiceRegistry& registry, const FrameRendererDesc& desc);

#if WG_ENABLE_NON_RETAIL
    /** @brief Add the panels of "Render" to the debug menu. Requires the frame renderer. */
    WG_ENGINE_API void register_debug_ui(di::ServiceRegistry& registry);
#endif

} // namespace wmoge::render
