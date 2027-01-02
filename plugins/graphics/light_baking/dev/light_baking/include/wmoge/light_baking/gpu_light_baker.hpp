// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/light_baking/export.hpp>
#include <wmoge/scene_tools/light_baker.hpp>

#include <mutex>
#include <string>

namespace wmoge::light_baking {

    /** @brief Quality of the results. */
    struct GpuLightBakerDesc {
        std::string shader_folder{};         ///< Contains `engine.wgshaders` and `light_baking.wgshaders`.
        u32         probe_paths      = 4096; ///< Of each probe. A multiple of 64.
        u32         reflection_size  = 256;  ///< Pixels of a face of a cubemap. A power of two.
        u32         reflection_paths = 128;  ///< Of each pixel.
    };

    /**
     * @brief Traces light with compute shaders. It needs no ray tracing hardware.
     *
     * The static scene stays on the GPU between two results, so all volumes of a scene prepare it only once.
     */
    class GpuLightBaker final : public scene_tools::LightBaker {
    public:
        WG_LIGHT_BAKING_API explicit GpuLightBaker(GpuLightBakerDesc desc);
        WG_LIGHT_BAKING_API ~GpuLightBaker() override;

        [[nodiscard]] WG_LIGHT_BAKING_API u64 get_hash() const override;

        [[nodiscard]] WG_LIGHT_BAKING_API bool bake_probes(
            const scene_tools::LightBakeSceneSource& scene,
            const scene_tools::ProbeGrid&            grid,
            cooking::CookContext&                    context
        ) const override;

        [[nodiscard]] WG_LIGHT_BAKING_API bool bake_reflection(
            const scene_tools::LightBakeSceneSource& scene,
            const Vec3&                              position,
            cooking::CookContext&                    context
        ) const override;

    private:
        GpuLightBakerDesc      m_desc;
        mutable std::once_flag m_once;
        mutable u64            m_hash = 0;
    };

} // namespace wmoge::light_baking
