// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/flags.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/debug_name.hpp>
#include <wmoge/rhi/resources.hpp>

#include <array>

namespace wmoge::rhi {

    struct Shader;
    using ShaderHandle = Handle<Shader>;

    /** @brief First descriptor set that CommandBuffer::bind_resources fills. Set 0 holds the bindless tables. */
    inline constexpr u32 FIRST_RESOURCE_SET = 1;

    /** @brief Number of consecutive sets for bind_resources. */
    inline constexpr u32 RESOURCE_SET_COUNT = 2;

    /** @brief Slots of each of these sets, numbered from zero. */
    inline constexpr u32 MAX_BINDINGS = 16;

    /** @brief Buffer ranges start at a multiple of this many bytes. Suits every supported GPU. */
    inline constexpr u64 BUFFER_BINDING_ALIGNMENT = 256;

    /** @brief Bytes of root constants, a multiple of four. */
    inline constexpr u32 MAX_ROOT_CONSTANT_SIZE = 128;

    enum class ShaderStage : u8 {
        Vertex  = 1 << 0,
        Pixel   = 1 << 1,
        Compute = 1 << 2,
        Mesh    = 1 << 3, ///< Requires DeviceCaps::has_mesh_shaders. Task shaders are not supported.
    };

    [[nodiscard]] constexpr Flags<ShaderStage> operator|(ShaderStage lhs, ShaderStage rhs) noexcept {
        return Flags<ShaderStage>(lhs) | rhs;
    }

    enum class BindingType : u8 {
        SampledTexture,
        WritableTexture,
        Buffer,
        WritableBuffer,
        Sampler,
    };

    /** @brief One slot of a descriptor set as the shader declares it. */
    struct ShaderBinding {
        u32         set  = FIRST_RESOURCE_SET;
        u32         slot = 0;
        BindingType type = BindingType::SampledTexture;
    };

    /** @brief Interface of a shader, produced by the offline compiler. */
    struct ShaderLayout {
        Span<const ShaderBinding> bindings;
        u32                       root_constant_size = 0;
        std::array<u32, 3>        group_size{}; ///< Threads per group. Zero except for compute and mesh shaders.
    };

    /** @brief Everything is borrowed only during creation. Pipelines do not need their shaders afterwards. */
    struct ShaderDesc {
        DebugName        name;
        ShaderStage      stage       = ShaderStage::Vertex;
        StringView       entry_point = "main";
        Span<const byte> code; ///< Backend format. SPIR-V for Vulkan.
        ShaderLayout     layout;
    };

    /** @brief Resource for one slot of a descriptor set. Prefer the make functions. */
    struct ResourceBinding {
        u32               slot = 0;
        BindingType       type = BindingType::SampledTexture;
        TextureViewHandle texture;
        BufferHandle      buffer;
        u64               offset = 0;
        u64               size   = WHOLE_SIZE;
        SamplerHandle     sampler;
    };

    [[nodiscard]] constexpr ResourceBinding make_texture_binding(u32 slot, TextureViewHandle texture) noexcept {
        return {.slot = slot, .type = BindingType::SampledTexture, .texture = texture};
    }

    [[nodiscard]] constexpr ResourceBinding
    make_writable_texture_binding(u32 slot, TextureViewHandle texture) noexcept {
        return {.slot = slot, .type = BindingType::WritableTexture, .texture = texture};
    }

    [[nodiscard]] constexpr ResourceBinding
    make_buffer_binding(u32 slot, BufferHandle buffer, u64 offset = 0, u64 size = WHOLE_SIZE) noexcept {
        return {.slot = slot, .type = BindingType::Buffer, .buffer = buffer, .offset = offset, .size = size};
    }

    [[nodiscard]] constexpr ResourceBinding
    make_writable_buffer_binding(u32 slot, BufferHandle buffer, u64 offset = 0, u64 size = WHOLE_SIZE) noexcept {
        return {.slot = slot, .type = BindingType::WritableBuffer, .buffer = buffer, .offset = offset, .size = size};
    }

    [[nodiscard]] constexpr ResourceBinding make_sampler_binding(u32 slot, SamplerHandle sampler) noexcept {
        return {.slot = slot, .type = BindingType::Sampler, .sampler = sampler};
    }

} // namespace wmoge::rhi
