// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/flags.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/submission.hpp>

namespace wmoge::rhi {

    /** @brief How the GPU accesses a resource. Read states can be combined. Every other state stands alone. */
    enum class ResourceState : u32 {
        Undefined         = 0, ///< New texture without earlier access. Only valid as `before`. Waits for nothing.
        CopySource        = 1 << 0,
        CopyDestination   = 1 << 1,
        ShaderRead        = 1 << 2,
        ShaderWrite       = 1 << 3, ///< Includes shader reads.
        RenderTarget      = 1 << 4,
        DepthWrite        = 1 << 5, ///< Includes depth tests.
        DepthRead         = 1 << 6,
        IndexBuffer       = 1 << 7,
        IndirectArguments = 1 << 8,
        Present           = 1 << 9,
    };

    [[nodiscard]] constexpr Flags<ResourceState> operator|(ResourceState lhs, ResourceState rhs) noexcept {
        return Flags<ResourceState>(lhs) | rhs;
    }

    /** @brief States that never modify a resource. */
    inline constexpr Flags<ResourceState> READ_STATES = ResourceState::CopySource | ResourceState::ShaderRead
                                                        | ResourceState::DepthRead | ResourceState::IndexBuffer
                                                        | ResourceState::IndirectArguments;

    struct BufferRange {
        u64 offset = 0;
        u64 size   = WHOLE_SIZE;
    };

    /**
     * @brief Orders the accesses to one resource and changes its state. Set either the texture or the buffer.
     *
     * With `discard`, the old contents are lost, but earlier accesses in the `before` state still finish first. Use it
     * to reuse a resource whose contents no longer matter. It cannot be combined with a change of the queue type.
     *
     * Name the shader stages for ShaderRead and ShaderWrite. To move a resource between queue types, record the same
     * barrier on the source queue and then on the destination queue, and let the second submission wait for the first.
     */
    struct Barrier {
        TextureHandle        texture;
        TextureRange         texture_range;
        BufferHandle         buffer;
        BufferRange          buffer_range;
        Flags<ResourceState> before;
        Flags<ResourceState> after;
        Flags<ShaderStage>   before_stages;
        Flags<ShaderStage>   after_stages;
        QueueType            source_queue      = QueueType::Graphics;
        QueueType            destination_queue = QueueType::Graphics; ///< Equal to the source for ordinary barriers.
        bool                 discard           = false;
    };

} // namespace wmoge::rhi
