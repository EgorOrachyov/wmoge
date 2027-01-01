// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/material_tools/shader_graph.hpp>
#include <wmoge/render/material_source.generated.hpp>

namespace wmoge::material_tools {

    /** @brief Return what the graph of a material can do. */
    [[nodiscard]] const GraphDomain& get_material_domain();

    /** @brief Return the parameters and texture slots of a material. They borrow its names. */
    [[nodiscard]] GraphSlots get_slots(const render::MaterialSource& material);

    /**
     * @brief Check a material and create the HLSL file with its `get_surface` function.
     * @return False after reporting all problems.
     */
    [[nodiscard]] bool generate_material(
        const render::MaterialSource&     material,
        serialization_tools::Diagnostics& diagnostics,
        std::string&                      out_code
    );

    /** @brief Return whether an instance only replaces what its parent has. Reports all problems. */
    [[nodiscard]] bool check_instance(
        const render::MaterialInstanceSource& instance,
        const render::MaterialSource&         parent,
        serialization_tools::Diagnostics&     diagnostics
    );

} // namespace wmoge::material_tools
