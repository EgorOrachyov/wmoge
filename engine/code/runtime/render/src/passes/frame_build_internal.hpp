// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "../system_state_internal.hpp"
#include "view_history_internal.hpp"

#include <wmoge/engine/shaders/scene.generated.hpp>
#include <wmoge/math/geometry.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/renderer.hpp>

namespace wmoge::render::detail {

    /** @brief The view that a pass draws, with everything that the CPU needs for it. */
    struct ViewState {
        shaders::scene::View gpu;
        Frustum              frustum;
        Vec3                 position;
        f32                  size_scale = 1.0f; ///< Part of the image height per radius at a distance of one meter.
        shader::BufferRange  buffer;            ///< Contains `gpu`.
        rdg::BufferRef       buffer_ref;        ///< Null for a buffer in frame memory.
        shader::BufferRange  no_lights;         ///< `LightInfo` for passes without lights.
    };

    /** @brief Lights and shadows that the common binding set contains. Missing ones get placeholders. */
    struct LightInputs {
        shader::BufferRange info;
        shader::BufferRange lights;
        shader::BufferRange tiles;
        PersistentBuffer    cells;
        ShadowTexture       atlas;
        ShadowTexture       cascades;
    };

    /** @brief Inputs of all effects while a renderer adds its passes. */
    struct FrameBuild {
        rdg::RenderGraph&  graph;
        RenderSystemState& system;
        SceneState&        scene;
        const ViewState&   view;
        rhi::Extent3D      extent;        ///< Pixels of the rendered scene.
        rhi::Extent3D      output_extent; ///< Pixels of the target.
        LightInputs        lights;        ///< Empty in passes before the shadows.

        [[nodiscard]] Vec2 get_output_size() const noexcept {
            return {static_cast<f32>(output_extent.width), static_cast<f32>(output_extent.height)};
        }

        [[nodiscard]] FrameBuild with_view(const ViewState& other) const noexcept {
            return {
                .graph         = graph,
                .system        = system,
                .scene         = scene,
                .view          = other,
                .extent        = extent,
                .output_extent = output_extent,
                .lights        = lights,
            };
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

    /** @brief Copy data into the memory of the current frame. */
    [[nodiscard]] Result<shader::BufferRange> copy_to_frame(rhi::Device& device, Span<const byte> data) noexcept;

    template<typename T>
    [[nodiscard]] Result<shader::BufferRange> copy_to_frame(rhi::Device& device, const T& value) noexcept {
        return copy_to_frame(device, std::as_bytes(Span<const T>(&value, 1)));
    }

    /**
     * @brief Run a compute shader. Does nothing without a pipeline, which only the null device allows.
     * @param common Common binding set, or null if the shader does not use it.
     * @param resources Set 2 with the common set, otherwise set 1.
     * @param params Root constants, if the shader has any.
     */
    template<typename Set, typename... Params>
    void run_shader(
        rdg::PassContext&           context,
        rhi::ComputePipelineHandle  pipeline,
        const Vec3u&                groups,
        const shaders::scene::Set1* common,
        const Set&                  resources,
        const Params&... params
    ) noexcept {
        if (pipeline) {
            rhi::CommandBuffer& commands = context.get_command_buffer();
            commands.bind_pipeline(pipeline);
            if (common != nullptr) {
                commands.bind_resources(1, common->get_bindings());
            }

            commands.bind_resources(common != nullptr ? 2 : 1, resources.get_bindings());
            (commands.set_root_constants(params), ...);
            commands.dispatch(groups.x, groups.y, groups.z);
        }
    }

    /** @brief Run a compute shader with groups of 8 x 8 pixels once for each pixel. */
    template<typename Set, typename... Params>
    void run_image_shader(
        rdg::PassContext&           context,
        rhi::ComputePipelineHandle  pipeline,
        const rhi::Extent3D&        extent,
        const shaders::scene::Set1* common,
        const Set&                  resources,
        const Params&... params
    ) noexcept {
        run_shader(
            context,
            pipeline,
            {(extent.width + 7) / 8, (extent.height + 7) / 8, 1},
            common,
            resources,
            params...
        );
    }

    struct ViewSetup {
        rhi::Extent3D extent; ///< Pixels of the rendered scene.
        Vec2          jitter; ///< Pixels.
        f32           mip_bias                  = 0.0f;
        bool          allows_automatic_exposure = false; ///< Requires an initialized history.
    };

    /** @brief Calculate the view of a renderer, copy it to the GPU and remember it for the next image. */
    Status make_view(
        RenderSystemState&   system,
        const RenderContext& context,
        const Exposure&      exposure,
        const ViewSetup&     setup,
        ViewHistory&         history,
        ViewState&           out_view
    ) noexcept;

} // namespace wmoge::render::detail
