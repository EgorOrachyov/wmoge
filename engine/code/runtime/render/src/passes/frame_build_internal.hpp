// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "../system_state_internal.hpp"

#include <wmoge/engine/shaders/scene.generated.hpp>
#include <wmoge/math/geometry.hpp>
#include <wmoge/render/renderer.hpp>

namespace wmoge::render::detail {

    /** @brief The view that a pass draws, with everything that the CPU needs for it. */
    struct ViewState {
        shaders::scene::View gpu;
        Frustum              frustum;
        Vec3                 position;
        f32                  size_scale = 1.0f; ///< Part of the image height per radius at a distance of one meter.
        shader::BufferRange  buffer;            ///< Contains `gpu`.
    };

    /** @brief What a renderer remembers about its earlier images. */
    struct ViewHistory {
        Mat4 clip_from_world;
        bool is_valid = false;

        /** @brief Start again, for example after a cut. Nothing seems to move in the next image. */
        void drop() noexcept { is_valid = false; }
    };

    /** @brief Inputs of all effects while a renderer adds its passes. */
    struct FrameBuild {
        rdg::RenderGraph&  graph;
        RenderSystemState& system;
        SceneState&        scene;
        const ViewState&   view;
        rhi::Extent3D      extent; ///< Pixels of all images before the output.

        [[nodiscard]] FrameBuild with_view(const ViewState& other) const noexcept {
            return {.graph = graph, .system = system, .scene = scene, .view = other, .extent = extent};
        }

        /** @brief Create a temporary texture with one pixel for each pixel of the view. */
        [[nodiscard]] rdg::TextureRef create_image(rdg::GraphName name, rhi::Format format) const noexcept;

        /** @brief Fill the common binding set. */
        [[nodiscard]] shaders::scene::Set1 get_common_set() const noexcept;

        /** @brief Declare the reads of the common binding set. */
        void read_common_set(
            rdg::PassBuilder&       pass,
            Flags<rhi::ShaderStage> stages = rhi::ShaderStage::Vertex | rhi::ShaderStage::Pixel
        ) const noexcept;
    };

    /** @brief Run a compute shader with groups of 8 x 8 pixels once for each pixel. */
    void dispatch_image(rhi::CommandBuffer& commands, const rhi::Extent3D& extent) noexcept;

    /** @brief Copy data into the memory of the current frame. */
    [[nodiscard]] Result<shader::BufferRange> copy_to_frame(rhi::Device& device, Span<const byte> data) noexcept;

    /** @brief Calculate the view of a renderer, copy it to the GPU and remember it for the next image. */
    Status make_view(
        RenderSystemState&         system,
        const RenderContext&       context,
        const PostProcessSettings& post_process,
        const RenderTarget&        target,
        ViewHistory&               history,
        ViewState&                 out_view
    ) noexcept;

} // namespace wmoge::render::detail
