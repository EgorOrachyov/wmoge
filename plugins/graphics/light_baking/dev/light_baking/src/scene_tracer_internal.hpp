// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "cubemap_internal.hpp"
#include "gpu_commands_internal.hpp"
#include "material_images_internal.hpp"
#include "probe_results_internal.hpp"
#include "scene_geometry_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/scene_tools/light_bake_source.generated.hpp>

#include <functional>

namespace wmoge::light_baking::detail {

    /** @brief Static scene on the GPU with the shaders that trace light through it. */
    class SceneTracer {
    public:
        explicit SceneTracer(rhi::Device& device) noexcept
            : m_device(device) {}

        ~SceneTracer();

        SceneTracer(const SceneTracer&)            = delete;
        SceneTracer& operator=(const SceneTracer&) = delete;

        /** @brief Read the assets of a scene. Return false after reporting a failure. */
        [[nodiscard]] bool initialize(
            const std::string&                       shader_folder,
            const scene_tools::LightBakeSceneSource& scene,
            cooking::CookContext&                    context
        );

        /** @brief Collect the light at all probes of a grid. Probes that see backs of surfaces are not valid. */
        Status trace_probes(const scene_tools::ProbeGrid& grid, u32 path_count, ProbeResults& out_results);

        /**
         * @brief Collect the light that one point sees in all directions.
         * @param[out] out_hidden Part of the paths between zero and one that first meets the back of a surface.
         */
        Status trace_reflection(const Vec3& position, u32 path_count, Cubemap& cubemap, f32& out_hidden);

    private:
        /** @brief Record one step, given the number of its first item and the number of items. */
        using StepFunction = std::function<void(rhi::CommandBuffer& commands, u32 first, u32 count)>;

        Status upload(SceneGeometry& geometry, const scene_tools::LightBakeSceneSource& scene);

        /** @brief Run several frames that each take a fraction of a second, so that the GPU stays responsive. */
        Status run_steps(u32 item_count, u32 max_count, u32& io_count, const StepFunction& record);

        template<typename Params>
        void dispatch(
            rhi::CommandBuffer&        commands,
            rhi::ComputePipelineHandle pipeline,
            const Params&              params,
            u32                        group_count_x,
            u32                        group_count_y
        ) const;

        Status create_sums(u32 count);
        Status read_sums(u32 count, std::vector<Vec4>& out_sums);
        void destroy_sums() noexcept;

    private:
        rhi::Device&               m_device;
        MaterialImages             m_images;
        rhi::BufferHandle          m_scene;
        rhi::BufferHandle          m_nodes;
        rhi::BufferHandle          m_triangles;
        rhi::BufferHandle          m_lights;
        rhi::BufferHandle          m_sums;
        rhi::ComputePipelineHandle m_probes_pipeline;
        rhi::ComputePipelineHandle m_reflection_pipeline;
    };

} // namespace wmoge::light_baking::detail
