// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/rhi/backend/command_checker.hpp>
#include <wmoge/rhi/backend/pipeline_layout.hpp>
#include <wmoge/rhi/backend/resource_name.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/swapchain.hpp>

namespace wmoge::rhi {

    using backend::PipelineInfo;
    using backend::PipelineLayout;
    using backend::ResourceName;

    struct NullBuffer {
        ResourceName       name;
        u64                size = 0;
        Flags<BufferUsage> usage;
        MemoryKind         memory = MemoryKind::GpuOnly;
        byte*              data   = nullptr;
    };

    struct NullTexture {
        ResourceName      name;
        TextureDesc       desc; ///< Without its name.
        u64               size = 0;
        TextureViewHandle default_view;
        TextureViewHandle first_view; ///< Most recent view of the list.
        bool              is_swapchain = false;
    };

    struct NullTextureView {
        TextureHandle     texture;
        TextureType       type = TextureType::Texture2D;
        TextureRange      range;
        u32               sampled_index = 0;
        TextureViewHandle previous;
        TextureViewHandle next;
    };

    struct NullSampler {
        ResourceName name;
        u32          index = 0;
    };

    struct NullShader {
        ResourceName   name;
        ShaderStage    stage = ShaderStage::Vertex;
        PipelineLayout layout;
    };

    struct NullPipeline {
        ResourceName name;
        PipelineInfo info;
    };

    struct NullSwapchain {
        ResourceName  name;
        SwapchainInfo info;
        TextureHandle image;
        bool          is_acquired = false;
        bool          is_rendered = false; ///< Named by a submission after acquisition.
    };

} // namespace wmoge::rhi
