// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/material_tools/shader_graph.hpp>
#include <wmoge/render/screen_effect_source.generated.hpp>

namespace wmoge::material_tools {

    /** @brief Return what the graph of a screen effect can do. */
    [[nodiscard]] const GraphDomain& get_screen_effect_domain();

    /**
     * @brief Check a screen effect and create the HLSL file with its `evaluate_screen_effect` function.
     * @return False after reporting all problems.
     */
    [[nodiscard]] bool generate_screen_effect(
        const render::ScreenEffectSource& effect,
        serialization_tools::Diagnostics& diagnostics,
        std::string&                      out_code
    );

} // namespace wmoge::material_tools
