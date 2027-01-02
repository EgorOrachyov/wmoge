// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/render/material_source.generated.hpp>
#include <wmoge/render/shader_graph_source.generated.hpp>
#include <wmoge/render/texture.generated.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <string>
#include <vector>

namespace wmoge::material_tools {

    /** @brief What the slot of a node names. */
    enum class GraphSlotKind : u8 {
        None,
        Parameter,
        Texture,
        NormalMap, ///< Texture with TextureUse::Normal.
    };

    struct GraphNodeInput {
        StringView name;
        u32        size = 0; ///< Number of channels. Zero accepts any and adapts to the other inputs.
        StringView initial;  ///< HLSL used without a value. Empty makes the input required.
    };

    /**
     * @brief Kind of node.
     *
     * The code can contain `$0` to `$3` for the inputs, `$n` for the size of the result without one channel, and `$s`
     * for the position of the slot.
     */
    struct GraphNodeType {
        StringView                  name;
        StringView                  code;
        u32                         size = 0; ///< Channels of the result. Zero takes the size of the inputs.
        std::vector<GraphNodeInput> inputs{};
        GraphSlotKind               slot         = GraphSlotKind::None;
        u32                         sample_count = 0; ///< Reads of textures in addition to that of a slot.
    };

    /** @brief Value that a graph can set. Its code contains `$0` for the value. */
    struct GraphOutput {
        StringView name;
        u32        size = 1;
        StringView code;
    };

    /** @brief What a graph can do in one kind of shader. All domains share the nodes for math. */
    struct GraphDomain {
        std::vector<GraphNodeType> nodes;
        std::vector<GraphOutput>   outputs;
        u32                        max_nodes            = 256;
        u32                        max_texture_samples  = 32;
        u32                        max_parameter_values = 64;
        u32                        max_textures         = 16;
    };

    struct GraphParameter {
        StringView name;
        u32        size = 1;
    };

    struct GraphTexture {
        StringView         name;
        render::TextureUse use = render::TextureUse::Color;
    };

    /** @brief Parameters and textures of an asset with a graph. Parameters are stored one after the other. */
    struct GraphSlots {
        std::vector<GraphParameter> parameters;
        std::vector<GraphTexture>   textures;
    };

    /** @brief Return the parameters and texture slots of an asset. They borrow its names. */
    [[nodiscard]] GraphSlots get_slots(
        Span<const render::MaterialParameterSource>   parameters,
        Span<const render::MaterialTextureSlotSource> textures
    );

    /** @brief Generated code of a graph. */
    struct GraphCode {
        std::string statements; ///< One per line. They read `input` and change the outputs.
        u32         operation_count = 0;
        u32         sample_count    = 0;
    };

    /** @brief Return whether the slots have names and sizes that fit the domain. Reports all problems. */
    [[nodiscard]] bool
    check_slots(const GraphSlots& slots, const GraphDomain& domain, serialization_tools::Diagnostics& diagnostics);

    /**
     * @brief Check a graph and turn it into HLSL. Nodes that affect no output create no code.
     * @return False after reporting all problems with the names of their nodes.
     */
    [[nodiscard]] bool compile_graph(
        const render::ShaderGraphSource&  graph,
        const GraphSlots&                 slots,
        const GraphDomain&                domain,
        serialization_tools::Diagnostics& diagnostics,
        GraphCode&                        out_code
    );

} // namespace wmoge::material_tools
