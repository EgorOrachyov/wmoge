// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/vec.hpp>
#include <wmoge/scene_tools/light_bake_source.generated.hpp>

namespace wmoge::scene_tools {

    /** @brief Raise it whenever the C++ code of a baker gives another result for the same scene. */
    inline constexpr u32 LIGHT_BAKE_VERSION = 1;

    /** @brief Kinds of derived assets. Their keys are the node IDs that lead to the component. */
    inline constexpr const char* LIGHT_PROBES_KIND = "light_probes";
    inline constexpr const char* REFLECTION_KIND   = "reflection";

    /**
     * @brief Calculates baked light from everything that is static in a scene. Called from several threads.
     *
     * Meshes, materials and textures of the scene are inputs of the context. Each function sets the description and the
     * parts of the result, or returns false after reporting all problems.
     */
    class LightBaker {
    public:
        virtual ~LightBaker() = default;

        /**
         * @brief Hash of the compiled shaders and the quality. Results with another value are not used again, so a
         * program that loads baked light needs the baker, but not a GPU.
         */
        [[nodiscard]] virtual u64 get_hash() const = 0;

        /** @brief Make a `LightProbes` asset. */
        [[nodiscard]] virtual bool
        bake_probes(const LightBakeSceneSource& scene, const ProbeGrid& grid, cooking::CookContext& context) const = 0;

        /** @brief Make a `Texture` asset with the cubemap seen from a position. */
        [[nodiscard]] virtual bool bake_reflection(
            const LightBakeSceneSource& scene,
            const Vec3&                 position,
            cooking::CookContext&       context
        ) const = 0;
    };

} // namespace wmoge::scene_tools
