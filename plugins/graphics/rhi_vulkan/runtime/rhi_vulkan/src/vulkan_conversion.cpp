// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_conversion_internal.hpp"

namespace wmoge::rhi_vulkan {

    VkFormat to_vulkan(rhi::Format format) noexcept {
        switch (format) {
            using enum rhi::Format;
            case R8Unorm:
                return VK_FORMAT_R8_UNORM;
            case R8Uint:
                return VK_FORMAT_R8_UINT;
            case Rg8Unorm:
                return VK_FORMAT_R8G8_UNORM;
            case Rgba8Unorm:
                return VK_FORMAT_R8G8B8A8_UNORM;
            case Rgba8UnormSrgb:
                return VK_FORMAT_R8G8B8A8_SRGB;
            case Rgba8Uint:
                return VK_FORMAT_R8G8B8A8_UINT;
            case Bgra8Unorm:
                return VK_FORMAT_B8G8R8A8_UNORM;
            case Bgra8UnormSrgb:
                return VK_FORMAT_B8G8R8A8_SRGB;
            case Rgb10A2Unorm:
                return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
            case Rg11B10Float:
                return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
            case R16Unorm:
                return VK_FORMAT_R16_UNORM;
            case R16Uint:
                return VK_FORMAT_R16_UINT;
            case R16Float:
                return VK_FORMAT_R16_SFLOAT;
            case Rg16Unorm:
                return VK_FORMAT_R16G16_UNORM;
            case Rg16Uint:
                return VK_FORMAT_R16G16_UINT;
            case Rg16Float:
                return VK_FORMAT_R16G16_SFLOAT;
            case Rgba16Unorm:
                return VK_FORMAT_R16G16B16A16_UNORM;
            case Rgba16Uint:
                return VK_FORMAT_R16G16B16A16_UINT;
            case Rgba16Float:
                return VK_FORMAT_R16G16B16A16_SFLOAT;
            case R32Uint:
                return VK_FORMAT_R32_UINT;
            case R32Float:
                return VK_FORMAT_R32_SFLOAT;
            case Rg32Uint:
                return VK_FORMAT_R32G32_UINT;
            case Rg32Float:
                return VK_FORMAT_R32G32_SFLOAT;
            case Rgba32Uint:
                return VK_FORMAT_R32G32B32A32_UINT;
            case Rgba32Float:
                return VK_FORMAT_R32G32B32A32_SFLOAT;
            case D16Unorm:
                return VK_FORMAT_D16_UNORM;
            case D32Float:
                return VK_FORMAT_D32_SFLOAT;
            case D32FloatS8Uint:
                return VK_FORMAT_D32_SFLOAT_S8_UINT;
            case Bc1Unorm:
                return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
            case Bc1UnormSrgb:
                return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
            case Bc3Unorm:
                return VK_FORMAT_BC3_UNORM_BLOCK;
            case Bc3UnormSrgb:
                return VK_FORMAT_BC3_SRGB_BLOCK;
            case Bc4Unorm:
                return VK_FORMAT_BC4_UNORM_BLOCK;
            case Bc5Unorm:
                return VK_FORMAT_BC5_UNORM_BLOCK;
            case Bc6hUfloat:
                return VK_FORMAT_BC6H_UFLOAT_BLOCK;
            case Bc7Unorm:
                return VK_FORMAT_BC7_UNORM_BLOCK;
            case Bc7UnormSrgb:
                return VK_FORMAT_BC7_SRGB_BLOCK;
            case Undefined:
            case Count:
                break;
        }

        return VK_FORMAT_UNDEFINED;
    }

    VkCompareOp to_vulkan(rhi::CompareOp op) noexcept {
        switch (op) {
            using enum rhi::CompareOp;
            case Less:
                return VK_COMPARE_OP_LESS;
            case Equal:
                return VK_COMPARE_OP_EQUAL;
            case LessOrEqual:
                return VK_COMPARE_OP_LESS_OR_EQUAL;
            case Greater:
                return VK_COMPARE_OP_GREATER;
            case NotEqual:
                return VK_COMPARE_OP_NOT_EQUAL;
            case GreaterOrEqual:
                return VK_COMPARE_OP_GREATER_OR_EQUAL;
            case Always:
                return VK_COMPARE_OP_ALWAYS;
            case Never:
                break;
        }

        return VK_COMPARE_OP_NEVER;
    }

    VkFilter to_vulkan(rhi::Filter filter) noexcept {
        return filter == rhi::Filter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    }

    VkSamplerAddressMode to_vulkan(rhi::AddressMode mode) noexcept {
        switch (mode) {
            using enum rhi::AddressMode;
            case MirroredRepeat:
                return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
            case ClampToEdge:
                return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            case ClampToBorder:
                return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            case Repeat:
                break;
        }

        return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    }

    VkBorderColor to_vulkan(rhi::BorderColor color) noexcept {
        switch (color) {
            using enum rhi::BorderColor;
            case OpaqueBlack:
                return VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
            case OpaqueWhite:
                return VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
            case TransparentBlack:
                break;
        }

        return VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    }

    VkPrimitiveTopology to_vulkan(rhi::Topology topology) noexcept {
        switch (topology) {
            using enum rhi::Topology;
            case TriangleStrip:
                return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
            case LineList:
                return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
            case LineStrip:
                return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
            case PointList:
                return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
            case TriangleList:
                break;
        }

        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }

    VkCullModeFlags to_vulkan(rhi::CullMode mode) noexcept {
        switch (mode) {
            using enum rhi::CullMode;
            case Front:
                return VK_CULL_MODE_FRONT_BIT;
            case Back:
                return VK_CULL_MODE_BACK_BIT;
            case None:
                break;
        }

        return VK_CULL_MODE_NONE;
    }

    VkBlendFactor to_vulkan(rhi::BlendFactor factor) noexcept {
        switch (factor) {
            using enum rhi::BlendFactor;
            case One:
                return VK_BLEND_FACTOR_ONE;
            case SourceColor:
                return VK_BLEND_FACTOR_SRC_COLOR;
            case OneMinusSourceColor:
                return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
            case SourceAlpha:
                return VK_BLEND_FACTOR_SRC_ALPHA;
            case OneMinusSourceAlpha:
                return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            case DestinationColor:
                return VK_BLEND_FACTOR_DST_COLOR;
            case OneMinusDestinationColor:
                return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
            case DestinationAlpha:
                return VK_BLEND_FACTOR_DST_ALPHA;
            case OneMinusDestinationAlpha:
                return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
            case Zero:
                break;
        }

        return VK_BLEND_FACTOR_ZERO;
    }

    VkBlendOp to_vulkan(rhi::BlendOp op) noexcept {
        switch (op) {
            using enum rhi::BlendOp;
            case Subtract:
                return VK_BLEND_OP_SUBTRACT;
            case ReverseSubtract:
                return VK_BLEND_OP_REVERSE_SUBTRACT;
            case Min:
                return VK_BLEND_OP_MIN;
            case Max:
                return VK_BLEND_OP_MAX;
            case Add:
                break;
        }

        return VK_BLEND_OP_ADD;
    }

    VkStencilOp to_vulkan(rhi::StencilOp op) noexcept {
        switch (op) {
            using enum rhi::StencilOp;
            case Zero:
                return VK_STENCIL_OP_ZERO;
            case Replace:
                return VK_STENCIL_OP_REPLACE;
            case IncrementAndClamp:
                return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
            case DecrementAndClamp:
                return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
            case Invert:
                return VK_STENCIL_OP_INVERT;
            case IncrementAndWrap:
                return VK_STENCIL_OP_INCREMENT_AND_WRAP;
            case DecrementAndWrap:
                return VK_STENCIL_OP_DECREMENT_AND_WRAP;
            case Keep:
                break;
        }

        return VK_STENCIL_OP_KEEP;
    }

    VkAttachmentLoadOp to_vulkan(rhi::LoadOp op) noexcept {
        switch (op) {
            using enum rhi::LoadOp;
            case Clear:
                return VK_ATTACHMENT_LOAD_OP_CLEAR;
            case DontCare:
                return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            case Load:
                break;
        }

        return VK_ATTACHMENT_LOAD_OP_LOAD;
    }

    VkAttachmentStoreOp to_vulkan(rhi::StoreOp op) noexcept {
        return op == rhi::StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }

    VkDescriptorType to_vulkan(rhi::BindingType type) noexcept {
        switch (type) {
            using enum rhi::BindingType;
            case WritableTexture:
                return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            case Buffer:
            case WritableBuffer:
                return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            case Sampler:
                return VK_DESCRIPTOR_TYPE_SAMPLER;
            case SampledTexture:
                break;
        }

        return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    }

    VkPresentModeKHR to_vulkan(rhi::PresentMode mode) noexcept {
        switch (mode) {
            using enum rhi::PresentMode;
            case LowLatency:
                return VK_PRESENT_MODE_MAILBOX_KHR;
            case Immediate:
                return VK_PRESENT_MODE_IMMEDIATE_KHR;
            case VSync:
                break;
        }

        return VK_PRESENT_MODE_FIFO_KHR;
    }

    VkShaderStageFlagBits to_vulkan(rhi::ShaderStage stage) noexcept {
        switch (stage) {
            using enum rhi::ShaderStage;
            case Pixel:
                return VK_SHADER_STAGE_FRAGMENT_BIT;
            case Compute:
                return VK_SHADER_STAGE_COMPUTE_BIT;
            case Mesh:
                return VK_SHADER_STAGE_MESH_BIT_EXT;
            case Vertex:
                break;
        }

        return VK_SHADER_STAGE_VERTEX_BIT;
    }

    VkBufferUsageFlags to_vulkan(Flags<rhi::BufferUsage> usage) noexcept {
        VkBufferUsageFlags result = 0;
        const auto         add    = [&](rhi::BufferUsage bit, VkBufferUsageFlags flags) {
            if (usage.has(bit)) {
                result |= flags;
            }
        };
        add(rhi::BufferUsage::ShaderRead, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        add(rhi::BufferUsage::ShaderWrite, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        add(rhi::BufferUsage::Index, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        add(rhi::BufferUsage::IndirectArguments, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
        add(rhi::BufferUsage::CopySource, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        add(rhi::BufferUsage::CopyDestination, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        return result;
    }

    VkImageUsageFlags to_vulkan(Flags<rhi::TextureUsage> usage) noexcept {
        VkImageUsageFlags result = 0;
        const auto        add    = [&](rhi::TextureUsage bit, VkImageUsageFlags flags) {
            if (usage.has(bit)) {
                result |= flags;
            }
        };
        add(rhi::TextureUsage::Sampled, VK_IMAGE_USAGE_SAMPLED_BIT);
        add(rhi::TextureUsage::Writable, VK_IMAGE_USAGE_STORAGE_BIT);
        add(rhi::TextureUsage::RenderTarget, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        add(rhi::TextureUsage::DepthStencil, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        add(rhi::TextureUsage::CopySource, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        add(rhi::TextureUsage::CopyDestination, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        return result;
    }

    VkFormatFeatureFlags get_required_features(Flags<rhi::TextureUsage> usage) noexcept {
        VkFormatFeatureFlags result = 0;
        const auto           add    = [&](rhi::TextureUsage bit, VkFormatFeatureFlags flags) {
            if (usage.has(bit)) {
                result |= flags;
            }
        };
        add(rhi::TextureUsage::Sampled, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
        add(rhi::TextureUsage::Writable, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT);
        add(rhi::TextureUsage::RenderTarget, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT);
        add(rhi::TextureUsage::DepthStencil, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);
        add(rhi::TextureUsage::CopySource, VK_FORMAT_FEATURE_TRANSFER_SRC_BIT);
        add(rhi::TextureUsage::CopyDestination, VK_FORMAT_FEATURE_TRANSFER_DST_BIT);
        return result;
    }

    VkImageAspectFlags get_aspects(rhi::Format format) noexcept {
        const rhi::FormatInfo info = rhi::get_format_info(format);
        if (!info.has_depth) {
            return VK_IMAGE_ASPECT_COLOR_BIT;
        }

        return VK_IMAGE_ASPECT_DEPTH_BIT | (info.has_stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : VkImageAspectFlags{0});
    }

    StateAccess to_access(Flags<rhi::ResourceState> state, Flags<rhi::ShaderStage> stages) noexcept {
        using enum rhi::ResourceState;
        StateAccess result;
        const auto  add = [&](rhi::ResourceState bit, VkPipelineStageFlags2 bit_stages, VkAccessFlags2 access) {
            if (state.has(bit)) {
                result.stages |= bit_stages;
                result.access |= access;
            }
        };

        VkPipelineStageFlags2 shaders   = VK_PIPELINE_STAGE_2_NONE;
        const auto            add_stage = [&](rhi::ShaderStage bit, VkPipelineStageFlags2 stage) {
            if (stages.has(bit)) {
                shaders |= stage;
            }
        };
        add_stage(rhi::ShaderStage::Vertex, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT);
        add_stage(rhi::ShaderStage::Pixel, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
        add_stage(rhi::ShaderStage::Compute, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
        add_stage(rhi::ShaderStage::Mesh, VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT);

        constexpr VkPipelineStageFlags2 DEPTH_STAGES =
            VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        add(CopySource, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        add(CopyDestination, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        add(ShaderRead, shaders, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        add(ShaderWrite, shaders, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        add(RenderTarget,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        add(DepthWrite,
            DEPTH_STAGES,
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        add(DepthRead, DEPTH_STAGES, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
        add(IndexBuffer, VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT);
        add(IndirectArguments, VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
        return result;
    }

    VkImageLayout to_layout(Flags<rhi::ResourceState> state, VkImageLayout read_layout) noexcept {
        using enum rhi::ResourceState;
        if (state.empty()) {
            return VK_IMAGE_LAYOUT_UNDEFINED;
        }

        if (state.has(CopyDestination)) {
            return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        }

        if (state.has(ShaderWrite)) {
            return VK_IMAGE_LAYOUT_GENERAL;
        }

        if (state.has_any(RenderTarget | DepthWrite)) {
            return VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
        }

        return state.has(Present) ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : read_layout;
    }

} // namespace wmoge::rhi_vulkan
