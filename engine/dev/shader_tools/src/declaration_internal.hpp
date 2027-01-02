// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace wmoge::shader_tools {

    /** @brief Numeric type of a struct member in all languages. All of them align to four bytes. */
    struct ValueType {
        std::string_view name; ///< As written in declarations.
        std::string_view hlsl;
        std::string_view cpp;
        u32              size      = 0;
        bool             is_scalar = false;
    };

    /** @brief Return null for an unknown name. */
    [[nodiscard]] const ValueType* find_value_type(std::string_view name);

    struct StructMember {
        std::string name;
        std::string type;            ///< A value type or a struct.
        u32         array_count = 0; ///< Zero for a single value.
        u32         offset      = 0;
    };

    struct StructDecl {
        std::string               name;
        std::string               owner; ///< Shader that declares it.
        std::vector<StructMember> members;
        u32                       size = 0;
    };

    struct BindingDecl {
        std::string        name;
        std::string        type;   ///< HLSL type.
        std::string        format; ///< Texel format of a writable texture, as in HLSL.
        rhi::ShaderBinding binding;
        bool               is_included = false; ///< Declared by an included file.
    };

    struct OptionDecl {
        std::string              name;
        std::vector<std::string> values; ///< Empty for a bool.

        [[nodiscard]] u32 get_count() const { return values.empty() ? 2 : static_cast<u32>(values.size()); }
    };

    struct StateDecl {
        std::string                       name;
        rhi::Topology                     topology  = rhi::Topology::TriangleList;
        rhi::FillMode                     fill_mode = rhi::FillMode::Solid;
        rhi::CullMode                     cull_mode = rhi::CullMode::Back;
        rhi::DepthBias                    depth_bias;
        rhi::DepthStencilState            depth_stencil;
        std::vector<rhi::ColorTargetDesc> targets{1}; ///< Without formats.
    };

    struct StageDecl {
        rhi::ShaderStage stage = rhi::ShaderStage::Vertex;
        std::string      entry_point;
    };

    struct PassDecl {
        std::string            name;
        u32                    line = 0;
        std::vector<StageDecl> stages;
        std::vector<usize>     options;  ///< Indices of the options in use. The first one varies fastest.
        std::vector<StateDecl> states;   ///< Empty for compute.
        std::vector<bool>      variants; ///< Whether each option index is compiled.
        bool                   optimizes = true;
    };

    /** @brief One checked declaration file. */
    struct ShaderDecl {
        std::string              name;
        std::filesystem::path    path;
        std::vector<std::string> includes; ///< Names of directly included shaders.
        std::vector<StructDecl>  structs;
        std::string              constants; ///< Struct of the root constants, or empty.
        u32                      root_constant_size = 0;
        std::vector<BindingDecl> bindings; ///< Ordered by set and slot.
        std::vector<OptionDecl>  options;
        std::vector<PassDecl>    passes;
        u64                      interface_hash = 0;
    };

    /** @brief All shaders of one set, sorted by name. */
    using ShaderSet = std::map<std::string, ShaderDecl, std::less<>>;

    /** @brief Value of one option of a pass in a variant. */
    [[nodiscard]] u32 get_option_value(const ShaderDecl& shader, const PassDecl& pass, usize option, u32 variant);

    /** @brief Read and check all declarations. Return an empty diagnostic on success. */
    [[nodiscard]] std::string
    load_declarations(const std::vector<std::filesystem::path>& inputs, ShaderSet& out_shaders);

    /** @brief Parse a render state. Return an empty diagnostic on success. */
    [[nodiscard]] std::string parse_state(const std::string& file, const yaml::Node& node, StateDecl& out_state);

    /** @brief Format a diagnostic that editors can open. */
    [[nodiscard]] std::string make_error(const std::string& file, u32 line, const std::string& message);

} // namespace wmoge::shader_tools
