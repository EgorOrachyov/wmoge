// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/rhi/barrier.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/swapchain.hpp>

namespace wmoge::rhi {

    /**
     * @brief Checks shared by all backends. They log the first problem and return InvalidArgument.
     * Handles inside descriptors are not resolved. Format support remains with the backend.
     */
    WG_ENGINE_API Status validate(const DeviceDesc& desc) noexcept;
    WG_ENGINE_API Status validate(const BufferDesc& desc, const DeviceCaps& caps) noexcept;
    WG_ENGINE_API Status validate(const TextureDesc& desc, const DeviceCaps& caps) noexcept;
    WG_ENGINE_API Status validate(const TextureViewDesc& desc, const TextureDesc& texture) noexcept;
    WG_ENGINE_API Status validate(const SamplerDesc& desc, const DeviceCaps& caps) noexcept;
    WG_ENGINE_API Status validate(const ShaderDesc& desc) noexcept;
    WG_ENGINE_API Status validate(const GraphicsPipelineDesc& desc) noexcept;
    WG_ENGINE_API Status validate(const SwapchainDesc& desc) noexcept;
    WG_ENGINE_API Status validate(const Barrier& barrier) noexcept;

    /** @brief Usages that a resource needs to enter all of these states. */
    [[nodiscard]] WG_ENGINE_API Flags<TextureUsage> get_required_texture_usage(Flags<ResourceState> state) noexcept;
    [[nodiscard]] WG_ENGINE_API Flags<BufferUsage> get_required_buffer_usage(Flags<ResourceState> state) noexcept;

    /** @brief Whether the usages make sense for the format. The GPU can still lack support. */
    [[nodiscard]] WG_ENGINE_API bool is_valid_usage(Format format, Flags<TextureUsage> usage) noexcept;

    /** @brief Whether the range selects existing mips and layers. */
    [[nodiscard]] WG_ENGINE_API bool is_valid_range(const TextureRange& range, const TextureDesc& texture) noexcept;

    /** @brief Replace ALL_REMAINING with actual counts. Requires a valid range. */
    [[nodiscard]] WG_ENGINE_API TextureRange resolve(const TextureRange& range, const TextureDesc& texture) noexcept;

} // namespace wmoge::rhi
