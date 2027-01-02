// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "assets/effect_assets_internal.hpp"
#include "assets/geometry_internal.hpp"
#include "assets/light_probes_internal.hpp"
#include "assets/material_loader_internal.hpp"
#include "assets/materials_internal.hpp"
#include "assets/mesh_loader_internal.hpp"
#include "assets/screen_effects_internal.hpp"
#include "assets/streaming_internal.hpp"
#include "assets/texture_loader_internal.hpp"
#include "assets/textures_internal.hpp"
#include "debug/debug_state_internal.hpp"
#include "debug/debug_ui_pass_internal.hpp"
#include "pipelines_internal.hpp"
#include "scene/scene_state_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/render/upscaler.hpp>

#include <atomic>

namespace wmoge::render::detail {

    /** @brief Pipelines that do not depend on a material. */
    struct EnginePipelines {
        static constexpr usize SIDE_COUNT = 3; ///< One-sided, two-sided, mirrored.

        UploadPipelines             upload;
        rhi::ComputePipelineHandle  light_groups;
        rhi::GraphicsPipelineHandle depth_opaque[SIDE_COUNT];
        rhi::GraphicsPipelineHandle depth_cutout[SIDE_COUNT];
        rhi::GraphicsPipelineHandle shadow_opaque[SIDE_COUNT];
        rhi::GraphicsPipelineHandle shadow_cutout[SIDE_COUNT];
    };

    /** @brief Everything behind RenderSystem. Scenes, renderers and effects share it. */
    class RenderSystemState {
    public:
        RenderSystemState(
            Allocator&              allocator,
            rhi::Device&            device,
            rhi::Uploader&          uploader,
            const RenderSystemDesc& desc
        ) noexcept;
        ~RenderSystemState();

        RenderSystemState(const RenderSystemState&)            = delete;
        RenderSystemState& operator=(const RenderSystemState&) = delete;

        Status initialize(Span<const byte> shaders) noexcept;

        [[nodiscard]] const shader::ShaderLibrary* get_library() const noexcept {
            return m_library ? &*m_library : nullptr;
        }

        struct SceneEntry {
            SceneEntry(Allocator& allocator, RenderSystemState& system) noexcept
                : state(allocator, system),
                  scene(state) {}

            SceneState  state;
            RenderScene scene;
        };

        struct RendererEntry {
            Renderer* renderer = nullptr;
        };

        struct RendererType {
            StringId        name;
            RendererFactory factory = nullptr;
        };

        Allocator&              allocator;
        rhi::Device&            device;
        RendererSettings        settings;
        const RendererSettings& live_settings; ///< Only for fields marked `live`.
        MaterialPasses          passes;
        PageAllocator           packet_pages; ///< Shared by the packets of all scenes.
        PipelineCache           pipeline_cache;
        Geometry                geometry;
        Textures                textures;
        Materials               materials;
        EffectAssets            effects;
        LightProbeAssets        light_probes;
        ScreenEffects           screen_effects;
        EnginePipelines         pipelines;
        MeshLoader              mesh_loader;
        TextureLoader           texture_loader;
        MaterialLoader          material_loader;
        MaterialInstanceLoader  instance_loader;
        EffectLoader<Decal>     decal_loader;
        EffectLoader<LensFlare> lens_flare_loader;
        ScreenEffectLoader      screen_effect_loader;
        LightProbesLoader       light_probes_loader;
        Streaming               streaming;
#if WG_ENABLE_NON_RETAIL
        DebugUiPass debug_ui_pass;
        DebugState  debug;
#endif

        BoundedPool<SceneEntry*, RenderScene> scenes;
        BoundedPool<RendererEntry, Renderer>  renderers;
        FixedArray<RendererType, 16>          renderer_types;
        UpscalerType                          upscaler;

        u32 frame = 0; ///< Counts from one.
        /** @brief Report changes to meshes, textures and materials while rendering reads them. */
        void check_between_frames() const noexcept {
            WG_ASSERT(!is_drawing, "Create and destroy meshes, textures and materials between frames");
        }

        /// Between `render_apply` and the end of the frame. Only FrameRenderer sets it.
        std::atomic<bool> is_drawing{false};

        u64 upload_budget  = 0; ///< Bytes that the current frame can still copy.
        u64 uploaded_bytes = 0;

    private:
        Status create_pipelines() noexcept;

    private:
        Optional<shader::ShaderLibrary> m_library;
    };

    /** @brief Create a renderer with the constructor and `initialize` that all engine renderers have. */
    template<typename T>
    Result<Renderer*> make_renderer(RenderSystem& system, Allocator& allocator, const RendererDesc& desc) noexcept {
        void* const storage = allocator.try_allocate(sizeof(T), alignof(T), WG_ALLOC_META("renderer"));
        if (storage == nullptr) {
            return StatusCode::OutOfMemory;
        }

        auto* const renderer = std::construct_at(static_cast<T*>(storage), allocator, system.get_state());
        if (const Status status = renderer->initialize(desc.target); !status) {
            std::destroy_at(renderer);
            allocator.deallocate(renderer);
            return status;
        }

        return static_cast<Renderer*>(renderer);
    }

} // namespace wmoge::render::detail
