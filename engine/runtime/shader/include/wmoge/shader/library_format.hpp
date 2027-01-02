// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/shader.hpp>

#include <type_traits>

/**
 * @file
 * Binary layout of a shader library. `shader_tools` writes it and ShaderLibrary reads it in place.
 * Increase VERSION with every change, including changes to the values of the stored RHI enums.
 */
namespace wmoge::shader::format {

    inline constexpr u32 MAGIC   = 0x4853'4757; ///< "WGSH".
    inline constexpr u32 VERSION = 1;

    /** @brief Alignment of a library in memory and of its tables in the file. */
    inline constexpr usize ALIGNMENT = 8;

    enum class Target : u32 {
        Spirv = 1,
    };

    /** @brief Consecutive records of one table, or bytes of the text block. */
    struct Range {
        u32 first = 0;
        u32 count = 0;
    };

    /** @brief Table or byte block at an offset from the start of the file. */
    struct Section {
        u32 offset = 0;
        u32 count  = 0;
    };

    struct Header {
        u32     magic     = MAGIC;
        u32     version   = VERSION;
        u64     checksum  = 0; ///< Covers everything after this field.
        u32     file_size = 0;
        Target  target    = Target::Spirv;
        Section shaders;  ///< Sorted by name.
        Section passes;   ///< Grouped by shader.
        Section variants; ///< Grouped by pass and ordered by option index.
        Section stages;   ///< Grouped by variant.
        Section states;   ///< Grouped by pass.
        Section targets;  ///< Grouped by state.
        Section bindings; ///< Grouped by shader. Stored as rhi::ShaderBinding.
        Section text;     ///< Bytes of all names.
        Section code;     ///< Bytes. Identical code is stored once.
    };

    struct Shader {
        u64   interface_hash = 0;
        Range name;
        Range passes;
        Range bindings;
        u32   root_constant_size = 0;
        u32   reserved           = 0;
    };

    struct Pass {
        Range name;
        Range variants;
        Range states; ///< Empty for compute passes.
        u32   shader = 0;
    };

    /** @brief One combination of options. Excluded combinations have no stages. */
    struct Variant {
        u32   pass = 0;
        Range stages;
    };

    struct Stage {
        rhi::ShaderStage stage       = rhi::ShaderStage::Vertex;
        u8               reserved[3] = {};
        Range            entry_point;
        Range            code; ///< Bytes relative to the code block.
        u32              group_size[3] = {};
    };

    /** @brief Fixed state of a graphics pipeline. */
    struct State {
        Range                  name; ///< Empty for the only state of a pass.
        Range                  targets;
        rhi::DepthBias         depth_bias;
        rhi::Topology          topology  = rhi::Topology::TriangleList;
        rhi::FillMode          fill_mode = rhi::FillMode::Solid;
        rhi::CullMode          cull_mode = rhi::CullMode::Back;
        rhi::DepthStencilState depth_stencil;
        u8                     reserved[2] = {};
    };

    /** @brief Blending of one color target. A state with one target applies it to all. */
    struct ColorTarget {
        rhi::BlendState blend;
        u8              write_mask = 0;
    };

    static_assert(sizeof(Header) == 96 && sizeof(Shader) == 40 && sizeof(Pass) == 28 && sizeof(Variant) == 12);
    static_assert(sizeof(Stage) == 32 && sizeof(State) == 48 && sizeof(ColorTarget) == 8);
    static_assert(sizeof(rhi::DepthStencilState) == 15 && sizeof(rhi::BlendState) == 7);
    static_assert(sizeof(rhi::ShaderBinding) == 12 && std::is_trivially_copyable_v<rhi::ShaderBinding>);
    static_assert(std::is_trivially_copyable_v<Header> && std::is_trivially_copyable_v<State>);

} // namespace wmoge::shader::format
