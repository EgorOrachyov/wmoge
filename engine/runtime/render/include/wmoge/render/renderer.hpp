// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/post_process.generated.hpp>
#include <wmoge/render/render_scene.hpp>
#include <wmoge/render/render_types.hpp>

namespace wmoge::render {

    class RenderSystem;

    struct RendererDesc {
        StringId     implementation = "preview"_sid; ///< Name given to RenderSystem::add_renderer_type.
        ViewType     type           = ViewType::Main;
        RenderTarget target;
    };

    /** @brief Everything that changes between two images of a renderer. */
    struct RenderContext {
        rdg::RenderGraph&              graph;
        RenderScene&                   scene; ///< Its packet was applied in this frame.
        rdg::TextureRef                target;
        Camera                         camera;
        FrameTime                      time;
        const PostProcessSettings&     post_process;
        ColorTableBlend                color_table_blend{};
        Span<const ActiveScreenEffect> screen_effects{};
        bool                           camera_cut = false; ///< Drop the history.
    };

    /** @brief Draws scenes from one primary view. Shadow maps and other views stay inside. */
    class Renderer {
    public:
        WG_ENGINE_API Renderer() noexcept;
        WG_ENGINE_API virtual ~Renderer();

        Renderer(const Renderer&)            = delete;
        Renderer& operator=(const Renderer&) = delete;

        /** @brief Add the passes of one image to the graph. */
        virtual Status render(const RenderContext& context) noexcept = 0;

        /** @brief Change size or format between frames. */
        virtual Status set_target(const RenderTarget& target) noexcept = 0;

        [[nodiscard]] virtual MaterialPasses get_material_passes() const noexcept = 0;
    };

    /** @brief Create a renderer with memory from the allocator. RenderSystem destroys it. */
    using RendererFactory = Result<Renderer*> (*)(RenderSystem& system, Allocator& allocator, const RendererDesc& desc);

} // namespace wmoge::render
