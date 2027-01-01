// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace render {
        class RenderSystem;
        struct RenderSystemDesc;
    } // namespace render

    template<>
    struct di::ServiceTraits<render::RenderSystem> {
        static constexpr StringView NAME = "render.render_system";
    };

} // namespace wmoge

namespace wmoge::render {

    /** @brief Register the render system. Requires `rhi::Device`, `rhi::Uploader` and an allocator. */
    WG_ENGINE_API void register_services(di::ServiceRegistry& registry, const RenderSystemDesc& desc);

} // namespace wmoge::render
