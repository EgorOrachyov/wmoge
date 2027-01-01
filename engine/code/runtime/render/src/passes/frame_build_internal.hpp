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

    /** @brief Inputs of all effects while a renderer adds its passes. */
    struct FrameBuild {
        rdg::RenderGraph&  graph;
        RenderSystemState& system;
        SceneState&        scene;
        const ViewState&   view;

        /** @brief Fill the common binding set. */
        [[nodiscard]] shaders::scene::Set1 get_common_set() const noexcept;

        /** @brief Declare the reads of the common binding set. */
        void read_common_set(rdg::PassBuilder& pass) const noexcept;
    };

    /** @brief Copy data into the memory of the current frame. */
    [[nodiscard]] Result<shader::BufferRange> copy_to_frame(rhi::Device& device, Span<const byte> data) noexcept;

    /** @brief Calculate the view of a renderer and copy it to the GPU. */
    Status make_view(
        RenderSystemState&   system,
        const RenderContext& context,
        const RenderTarget&  target,
        ViewState&           out_view
    ) noexcept;

} // namespace wmoge::render::detail
