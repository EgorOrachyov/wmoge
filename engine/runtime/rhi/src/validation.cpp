// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/rhi/validation.hpp>

#include "log_internal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace wmoge::rhi {

    namespace {

        [[nodiscard]] Status reject(StringView type, DebugName name, StringView problem) noexcept {
            WG_LOG_ERROR(LOG_RHI, "Invalid {} '{}': {}", type, name.view(), problem);
            return StatusCode::InvalidArgument;
        }

        template<typename E>
        [[nodiscard]] constexpr bool is_in_range(E value, E last) noexcept {
            return static_cast<u32>(value) <= static_cast<u32>(last);
        }

        [[nodiscard]] bool is_valid_state(Flags<ResourceState> state) noexcept {
            constexpr u32 ALL = static_cast<u32>(ResourceState::Present) * 2 - 1;
            return (state.bits() & ~ALL) == 0 && (READ_STATES.has_all(state) || std::has_single_bit(state.bits()));
        }

        /** @brief Shader states need stages, and all other states ignore them. */
        [[nodiscard]] bool has_matching_stages(Flags<ResourceState> state, Flags<ShaderStage> stages) noexcept {
            return state.has_any(ResourceState::ShaderRead | ResourceState::ShaderWrite) != stages.empty();
        }

    } // namespace

    Status validate(const DeviceDesc& desc) noexcept {
        constexpr u32 MAX_FRAMES_IN_FLIGHT = 3;

        const ResourceLimits& limits = desc.limits;
        if (desc.frames_in_flight == 0 || desc.frames_in_flight > MAX_FRAMES_IN_FLIGHT) {
            return reject("device", {}, "frames in flight must be 1 to 3");
        }

        if (desc.recording_slot_count == 0 || desc.max_command_buffers == 0 || desc.max_notifications == 0) {
            return reject("device", {}, "command buffer and notification limits must be positive");
        }

        if (desc.frame_data_size == 0 || desc.frame_data_size > std::numeric_limits<u32>::max()) {
            return reject("device", {}, "frame data must be positive and smaller than 4 GiB");
        }

        // Both tables keep their first slot for the fallback.
        if (std::min(limits.sampled_textures, limits.samplers) < 2) {
            return reject("device", {}, "bindless tables need at least two slots");
        }

        if (std::min(
                {limits.buffers,
                 limits.textures,
                 limits.texture_views,
                 limits.shaders,
                 limits.graphics_pipelines,
                 limits.compute_pipelines,
                 limits.swapchains}
            )
            == 0) {
            return reject("device", {}, "resource limits must be positive");
        }

        return StatusCode::Ok;
    }

    Status validate(const BufferDesc& desc, const DeviceCaps& caps) noexcept {
        if (desc.size == 0 || desc.size > caps.max_buffer_size) {
            return reject("buffer", desc.name, "unsupported size");
        }

        if (desc.usage.empty()) {
            return reject("buffer", desc.name, "missing usage");
        }

        if (!is_in_range(desc.memory, MemoryKind::Readback)) {
            return reject("buffer", desc.name, "unknown memory kind");
        }

        return StatusCode::Ok;
    }

    Status validate(const TextureDesc& desc, const DeviceCaps& caps) noexcept {
        const FormatInfo format  = get_format_info(desc.format);
        const Extent3D   extent  = desc.extent;
        const u32        largest = std::max({extent.width, extent.height, extent.depth});
        if (format.block_size == 0) {
            return reject("texture", desc.name, "missing format");
        }

        if (desc.usage.empty()) {
            return reject("texture", desc.name, "missing usage");
        }

        if (extent.width == 0 || extent.height == 0 || extent.depth == 0 || desc.layer_count == 0) {
            return reject("texture", desc.name, "empty extent");
        }

        bool is_size_supported = false;
        switch (desc.type) {
            case TextureType::Texture2D:
                is_size_supported = extent.depth == 1 && largest <= caps.max_texture_size_2d
                                    && desc.layer_count <= caps.max_texture_layers;
                break;
            case TextureType::Texture3D:
                is_size_supported = desc.layer_count == 1 && largest <= caps.max_texture_size_3d;
                break;
            case TextureType::Cube:
                is_size_supported = extent.depth == 1 && extent.width == extent.height && desc.layer_count % 6 == 0
                                    && largest <= caps.max_texture_size_cube
                                    && desc.layer_count <= caps.max_texture_layers;
                break;
        }

        if (!is_size_supported) {
            return reject("texture", desc.name, "unsupported extent or layer count for its type");
        }

        if (desc.mip_count == 0 || desc.mip_count > static_cast<u32>(std::bit_width(largest))) {
            return reject("texture", desc.name, "unsupported mip count");
        }

        if (extent.width % format.block_extent != 0 || extent.height % format.block_extent != 0) {
            return reject("texture", desc.name, "compressed textures need whole blocks");
        }

        if (!is_valid_usage(desc.format, desc.usage)) {
            return reject("texture", desc.name, "usage does not fit the format");
        }

        if (desc.type == TextureType::Texture3D
            && desc.usage.has_any(TextureUsage::RenderTarget | TextureUsage::DepthStencil)) {
            return reject("texture", desc.name, "3D textures cannot be attachments");
        }

        return StatusCode::Ok;
    }

    Status validate(const TextureViewDesc& desc, const TextureDesc& texture) noexcept {
        if (!is_valid_range(desc.range, texture)) {
            return reject("texture view", desc.name, "range exceeds the texture");
        }

        const bool is_3d = texture.type == TextureType::Texture3D;
        if ((desc.type == TextureType::Texture3D) != is_3d
            || (desc.type == TextureType::Cube && texture.type != TextureType::Cube)) {
            return reject("texture view", desc.name, "type does not fit the texture");
        }

        const TextureRange range = resolve(desc.range, texture);
        if (desc.type == TextureType::Cube && (range.base_layer % 6 != 0 || range.layer_count % 6 != 0)) {
            return reject("texture view", desc.name, "cube views need whole cubes");
        }

        return StatusCode::Ok;
    }

    Status validate(const SamplerDesc& desc, const DeviceCaps& caps) noexcept {
        if (desc.max_anisotropy == 0 || desc.max_anisotropy > std::max(caps.max_anisotropy, 1u)) {
            return reject("sampler", desc.name, "unsupported anisotropy");
        }

        if (!std::isfinite(desc.mip_bias) || !(desc.min_mip >= 0.0f) || !(desc.max_mip >= desc.min_mip)) {
            return reject("sampler", desc.name, "invalid mip range");
        }

        return StatusCode::Ok;
    }

    Status validate(const ShaderDesc& desc) noexcept {
        const ShaderLayout& layout = desc.layout;
        if (desc.code.empty() || desc.entry_point.empty()) {
            return reject("shader", desc.name, "missing code or entry point");
        }

        if (!std::has_single_bit(static_cast<u32>(desc.stage)) || !is_in_range(desc.stage, ShaderStage::Mesh)) {
            return reject("shader", desc.name, "needs exactly one stage");
        }

        if (layout.root_constant_size > MAX_ROOT_CONSTANT_SIZE || layout.root_constant_size % 4 != 0) {
            return reject("shader", desc.name, "unsupported root constant size");
        }

        const bool has_groups = desc.stage == ShaderStage::Compute || desc.stage == ShaderStage::Mesh;
        if (std::ranges::any_of(layout.group_size, [&](u32 size) { return (size != 0) != has_groups; })) {
            return reject("shader", desc.name, "group size does not fit the stage");
        }

        std::array<u32, RESOURCE_SET_COUNT> slots{};
        for (const ShaderBinding& binding : layout.bindings) {
            const u32 set = binding.set - FIRST_RESOURCE_SET; // Wraps around for set 0.
            if (set >= RESOURCE_SET_COUNT || binding.slot >= MAX_BINDINGS
                || !is_in_range(binding.type, BindingType::Sampler)) {
                return reject("shader", desc.name, "unsupported binding");
            }

            if ((slots[set] & (1u << binding.slot)) != 0) {
                return reject("shader", desc.name, "duplicate binding slot");
            }

            slots[set] |= 1u << binding.slot;
        }

        return StatusCode::Ok;
    }

    Status validate(const GraphicsPipelineDesc& desc) noexcept {
        if (desc.color_targets.size() > MAX_COLOR_TARGETS) {
            return reject("graphics pipeline", desc.name, "too many color targets");
        }

        for (const ColorTargetDesc& target : desc.color_targets) {
            const FormatInfo format = get_format_info(target.format);
            if (format.block_size == 0 || format.has_depth || format.is_compressed()) {
                return reject("graphics pipeline", desc.name, "color target needs a color format");
            }
        }

        const FormatInfo         depth = get_format_info(desc.depth_format);
        const DepthStencilState& state = desc.depth_stencil;
        if (desc.depth_format != Format::Undefined && !depth.has_depth) {
            return reject("graphics pipeline", desc.name, "depth target needs a depth format");
        }

        if ((!depth.has_depth && (state.tests_depth || state.writes_depth))
            || (!depth.has_stencil && state.tests_stencil)) {
            return reject("graphics pipeline", desc.name, "depth or stencil state without such a target");
        }

        if (desc.color_targets.empty() && !depth.has_depth) {
            return reject("graphics pipeline", desc.name, "needs a color or depth target");
        }

        if (desc.vertex_shader.is_null() == desc.mesh_shader.is_null()) {
            return reject("graphics pipeline", desc.name, "needs either a vertex or a mesh shader");
        }

        if (!desc.pixel_shader && !desc.color_targets.empty()) {
            return reject("graphics pipeline", desc.name, "color targets need a pixel shader");
        }

        return StatusCode::Ok;
    }

    Status validate(const SwapchainDesc& desc) noexcept {
        if (desc.width == 0 || desc.height == 0) {
            return reject("swapchain", desc.name, "empty size");
        }

        const SurfaceKind kind          = desc.surface.kind;
        const bool        needs_display = kind != SurfaceKind::Cocoa;
        if (!is_in_range(kind, SurfaceKind::Cocoa) || desc.surface.window == 0
            || (needs_display && !desc.surface.display)) {
            return reject("swapchain", desc.name, "incomplete surface");
        }

        return StatusCode::Ok;
    }

    Status validate(const Barrier& barrier) noexcept {
        const bool is_texture = !barrier.texture.is_null();
        if (is_texture == !barrier.buffer.is_null()) {
            return reject("barrier", {}, "needs either a texture or a buffer");
        }

        if (!is_valid_state(barrier.before) || !is_valid_state(barrier.after) || barrier.after.empty()) {
            return reject("barrier", {}, "unsupported combination of states");
        }

        const Flags<ResourceState> states      = barrier.before | barrier.after;
        const Flags<ResourceState> buffer_only = ResourceState::IndexBuffer | ResourceState::IndirectArguments;
        const Flags<ResourceState> texture_only =
            ResourceState::RenderTarget | ResourceState::DepthWrite | ResourceState::DepthRead | ResourceState::Present;
        if (states.has_any(is_texture ? buffer_only : texture_only)) {
            return reject("barrier", {}, "state does not fit the kind of resource");
        }

        if (!has_matching_stages(barrier.before, barrier.before_stages)
            || !has_matching_stages(barrier.after, barrier.after_stages)) {
            return reject("barrier", {}, "shader states need stages, other states have none");
        }

        if (!is_in_range(barrier.source_queue, QueueType::Transfer)
            || !is_in_range(barrier.destination_queue, QueueType::Transfer)) {
            return reject("barrier", {}, "unknown queue type");
        }

        if (barrier.discard && barrier.source_queue != barrier.destination_queue) {
            return reject("barrier", {}, "cannot discard contents while moving them to another queue");
        }

        return StatusCode::Ok;
    }

    Flags<TextureUsage> get_required_texture_usage(Flags<ResourceState> state) noexcept {
        Flags<TextureUsage> usage;
        const auto          require = [&](ResourceState bit, TextureUsage needed) {
            if (state.has(bit)) {
                usage |= needed;
            }
        };
        require(ResourceState::CopySource, TextureUsage::CopySource);
        require(ResourceState::CopyDestination, TextureUsage::CopyDestination);
        require(ResourceState::ShaderRead, TextureUsage::Sampled);
        require(ResourceState::ShaderWrite, TextureUsage::Writable);
        require(ResourceState::RenderTarget, TextureUsage::RenderTarget);
        require(ResourceState::DepthWrite, TextureUsage::DepthStencil);
        require(ResourceState::DepthRead, TextureUsage::DepthStencil);
        return usage;
    }

    Flags<BufferUsage> get_required_buffer_usage(Flags<ResourceState> state) noexcept {
        Flags<BufferUsage> usage;
        const auto         require = [&](ResourceState bit, BufferUsage needed) {
            if (state.has(bit)) {
                usage |= needed;
            }
        };
        require(ResourceState::CopySource, BufferUsage::CopySource);
        require(ResourceState::CopyDestination, BufferUsage::CopyDestination);
        require(ResourceState::ShaderRead, BufferUsage::ShaderRead);
        require(ResourceState::ShaderWrite, BufferUsage::ShaderWrite);
        require(ResourceState::IndexBuffer, BufferUsage::Index);
        require(ResourceState::IndirectArguments, BufferUsage::IndirectArguments);
        return usage;
    }

    bool is_valid_usage(Format format, Flags<TextureUsage> usage) noexcept {
        const FormatInfo info     = get_format_info(format);
        const bool       is_color = !info.has_depth && !info.is_compressed();
        return info.block_size != 0 && (info.has_depth || !usage.has(TextureUsage::DepthStencil))
               && (is_color || !usage.has_any(TextureUsage::RenderTarget | TextureUsage::Writable))
               && (!info.is_srgb || !usage.has(TextureUsage::Writable));
    }

    bool is_valid_range(const TextureRange& range, const TextureDesc& texture) noexcept {
        const auto fits = [](u32 base, u32 count, u32 total) {
            return base < total && count != 0 && (count == ALL_REMAINING || count <= total - base);
        };
        return fits(range.base_mip, range.mip_count, texture.mip_count)
               && fits(range.base_layer, range.layer_count, texture.layer_count);
    }

    TextureRange resolve(const TextureRange& range, const TextureDesc& texture) noexcept {
        TextureRange result = range;
        result.mip_count    = std::min(range.mip_count, texture.mip_count - range.base_mip);
        result.layer_count  = std::min(range.layer_count, texture.layer_count - range.base_layer);
        return result;
    }

} // namespace wmoge::rhi
