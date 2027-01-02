// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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
        shader::BufferRange  no_info;           ///< Zeros instead of `LightInfo` and `FogInfo`.
        f64                  time = 0.0;        ///< Seconds.
    };

    /** @brief Lights and shadows that the common binding set contains. Missing ones get placeholders. */
    struct LightInputs {
        shader::BufferRange info;
        shader::BufferRange lights;
        shader::BufferRange tiles;
        PersistentBuffer    cells;
        ShadowTexture       atlas;
        ShadowTexture       cascades;
        PersistentTexture   cloud_shadow; ///< Of the sun.
        PersistentTexture   sky_cubemap;  ///< Mirrored sky.
    };

    /** @brief Visible boxes with baked light. Missing parts get placeholders that shaders do not read. */
    struct IndirectInputs {
        shader::BufferRange volumes;
        shader::BufferRange reflections;
        rdg::TextureRef     probes[3]; ///< Red, green and blue.
        rdg::TextureRef     cubemaps;
    };

    /** @brief The finished fog and haze. Empty without any, otherwise one of the textures may be missing. */
    struct FogInputs {
        shader::BufferRange info;
        rdg::TextureRef     grid;
        rdg::TextureRef     haze;
    };

    /** @brief Bindings of indirect light, which several shaders declare in set 2 with the same names. */
    struct IndirectSet {
        IndirectInputs     inputs;
        rhi::SamplerHandle sampler;

        void read(rdg::PassBuilder& pass, Flags<rhi::ShaderStage> stages) const {
            for (const rdg::TextureRef texture : inputs.probes) {
                pass.read(texture, stages);
            }

            pass.read(inputs.cubemaps, stages);
        }

        template<typename Set>
        void fill(rdg::PassContext& context, Set& set) const noexcept {
            set.probe_volumes       = inputs.volumes;
            set.reflection_probes   = inputs.reflections;
            set.probes_red          = context.get_view(inputs.probes[0]);
            set.probes_green        = context.get_view(inputs.probes[1]);
            set.probes_blue         = context.get_view(inputs.probes[2]);
            set.reflection_cubemaps = context.get_view(inputs.cubemaps);
            set.linear_clamp        = sampler;
        }
    };

    /** @brief Bindings of fog, which several shaders declare in set 2 with the same names. */
    struct FogSet {
        FogInputs          inputs;
        rhi::SamplerHandle sampler;

        void read(rdg::PassBuilder& pass, Flags<rhi::ShaderStage> stages) const {
            pass.read(inputs.grid, stages);
            pass.read(inputs.haze, stages);
        }

        template<typename Set>
        void fill(rdg::PassContext& context, Set& set) const noexcept {
            set.fog_info     = inputs.info;
            set.fog_grid     = context.get_view(inputs.grid);
            set.haze         = context.get_view(inputs.haze);
            set.linear_clamp = sampler;
        }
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
        IndirectInputs     indirect;      ///< Empty like the lights.
        FogInputs          fog;           ///< Empty in passes before the fog.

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
                .indirect      = indirect,
                .fog           = fog,
            };
        }

        /** @brief Create a temporary texture with one pixel for each pixel of the view. */
        [[nodiscard]] rdg::TextureRef create_image(rdg::GraphName name, rhi::Format format) const noexcept;

        /** @brief Fill the common binding set. */
        [[nodiscard]] shaders::scene::Set1 get_common_set() const noexcept;

        /** @brief Return the bindings of indirect light with placeholders for everything missing. */
        [[nodiscard]] IndirectSet get_indirect_set() const noexcept;

        /** @brief Return the bindings of the fog, which is clear air if there is none. */
        [[nodiscard]] FogSet get_fog_set() const noexcept;

        /** @brief Declare the reads of the common binding set. */
        void read_common_set(
            rdg::PassBuilder&       pass,
            Flags<rhi::ShaderStage> stages = rhi::ShaderStage::Vertex | rhi::ShaderStage::Pixel
        ) const noexcept;
    };

    /** @brief Return the size of an effect that calculates one of four pixels. */
    [[nodiscard]] constexpr rhi::Extent3D get_half_extent(const rhi::Extent3D& extent) noexcept {
        return {.width = (extent.width + 1) / 2, .height = (extent.height + 1) / 2};
    }

    /** @brief Copy data into the memory of the current frame. */
    [[nodiscard]] Result<shader::BufferRange> copy_to_frame(rhi::Device& device, Span<const byte> data) noexcept;

    template<typename T>
    [[nodiscard]] Result<shader::BufferRange> copy_to_frame(rhi::Device& device, const T& value) noexcept {
        return copy_to_frame(device, std::as_bytes(Span<const T>(&value, 1)));
    }

    /** @brief Bind a compute shader and everything that it reads. */
    template<typename Set, typename... Params>
    void bind_shader(
        rdg::PassContext&           context,
        rhi::ComputePipelineHandle  pipeline,
        const shaders::scene::Set1* common,
        const Set&                  resources,
        const Params&... params
    ) noexcept {
        rhi::CommandBuffer& commands = context.get_command_buffer();
        commands.bind_pipeline(pipeline);
        if (common != nullptr) {
            commands.bind_resources(1, common->get_bindings());
        }

        commands.bind_resources(common != nullptr ? 2 : 1, resources.get_bindings());
        (commands.set_root_constants(params), ...);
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
            bind_shader(context, pipeline, common, resources, params...);
            context.get_command_buffer().dispatch(groups.x, groups.y, groups.z);
        }
    }

    struct IndirectGroups {
        rdg::BufferRef buffer;     ///< Contains `rhi::DispatchArguments`.
        u64            offset = 0; ///< Bytes.
    };

    /** @brief The same as `run_shader`, but the GPU knows the number of groups. */
    template<typename Set, typename... Params>
    void run_shader_indirect(
        rdg::PassContext&           context,
        rhi::ComputePipelineHandle  pipeline,
        const IndirectGroups&       groups,
        const shaders::scene::Set1* common,
        const Set&                  resources,
        const Params&... params
    ) noexcept {
        if (pipeline) {
            bind_shader(context, pipeline, common, resources, params...);
            context.get_command_buffer().dispatch_indirect(context.get_buffer(groups.buffer), groups.offset);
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
        bool          has_cloud_shadow          = false; ///< `LightInputs` will contain it.
        bool          has_sky_cubemap           = false; ///< `LightInputs` will contain it.
    };

    /** @brief Size of the repeating texture with the shadow of the clouds in meters. */
    inline constexpr f32 CLOUD_SHADOW_WIDTH = 16'000.0f;

    /** @brief Return the height of the camera in kilometers as the tables of the sky expect it. */
    [[nodiscard]] inline f32 get_camera_altitude(const ViewState& view) noexcept {
        return std::clamp(view.position.y * 0.001f, 0.001f, 50.0f);
    }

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
