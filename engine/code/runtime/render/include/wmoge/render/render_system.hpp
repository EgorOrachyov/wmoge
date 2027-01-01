// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/material.generated.hpp>
#include <wmoge/render/mesh_data.hpp>
#include <wmoge/render/render_scene.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/renderer.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>
#include <wmoge/rhi/device.hpp>

namespace wmoge::render {

    struct RenderSystemDesc {
        RendererSettings settings;
        Span<const byte> shaders; ///< Library `engine.wgshaders`. Borrowed until shutdown. Aligned to 8 bytes.
        MaterialPasses   passes = MaterialPass::Depth | MaterialPass::Forward | MaterialPass::Transparent;
    };

    /** @brief Material that uses the surface shader of the engine. */
    struct EngineMaterialDesc {
        BlendMode    blend     = BlendMode::Opaque;
        ShadingModel shading   = ShadingModel::Lit;
        bool         two_sided = false;
    };

    /** @brief Values of one instance of the engine material. */
    struct EngineMaterialValues {
        Color base_color   = {1.0f, 1.0f, 1.0f, 1.0f}; ///< Alpha is the opacity.
        f32   roughness    = 0.5f;
        f32   metallic     = 0.0f;
        f32   specular     = 0.5f;
        Color emission     = {0.0f, 0.0f, 0.0f}; ///< Nits.
        f32   cutout_value = 0.5f;
    };

    struct RenderSystemStats {
        u32 mesh_count              = 0;
        u32 material_count          = 0;
        u32 material_instance_count = 0;
        u64 geometry_memory         = 0; ///< Bytes in use.
        u64 waiting_bytes           = 0; ///< Geometry that waits for the upload budget.
        u64 uploaded_bytes          = 0; ///< In the last frame, without scenes.
    };

    /**
     * @brief Owns everything that all scenes and renderers share: geometry, materials and pipelines.
     *
     * A frame calls begin_frame, applies the packets of all scenes, then renders.
     *
     * @par Thread safety
     * Use from one thread at a time. Writers of packets are the exception.
     */
    class RenderSystem {
    public:
        WG_ENGINE_API RenderSystem(Allocator& allocator, rhi::Device& device) noexcept;
        WG_ENGINE_API ~RenderSystem();

        RenderSystem(const RenderSystem&)            = delete;
        RenderSystem& operator=(const RenderSystem&) = delete;

        /** @brief Reserve all memory and create the engine pipelines. */
        WG_ENGINE_API Status initialize(const RenderSystemDesc& desc) noexcept;

        /** @brief Destroy everything, including remaining scenes and renderers. The destructor does the same. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Upload shared data. Call it once per graph before scenes and renderers use it. */
        WG_ENGINE_API Status begin_frame(rdg::RenderGraph& graph) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<SceneHandle> create_scene() noexcept;
        WG_ENGINE_API void destroy_scene(SceneHandle scene) noexcept;
        [[nodiscard]] WG_ENGINE_API RenderScene& get_scene(SceneHandle scene) noexcept;

        /** @brief Add an implementation of Renderer. `preview` already exists. */
        WG_ENGINE_API Status add_renderer_type(StringId name, RendererFactory factory) noexcept;
        [[nodiscard]] WG_ENGINE_API Result<RendererHandle> create_renderer(const RendererDesc& desc) noexcept;
        WG_ENGINE_API void destroy_renderer(RendererHandle renderer) noexcept;
        [[nodiscard]] WG_ENGINE_API Renderer& get_renderer(RendererHandle renderer) noexcept;

        /** @brief Copy a mesh. Instances can use it at once and appear when its upload has finished. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<Mesh>> create_mesh(const MeshData& data) noexcept;

        /** @brief Remove a mesh after the removal of all its instances was applied. */
        WG_ENGINE_API void destroy_mesh(Handle<Mesh> mesh) noexcept;

        /** @brief Create the pipelines of a material. This takes long, so never do it during a game. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<Material>>
        create_engine_material(const EngineMaterialDesc& desc) noexcept;

        /** @brief Remove a material after all its instances. */
        WG_ENGINE_API void destroy_material(Handle<Material> material) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<Handle<MaterialInstance>>
        create_engine_instance(Handle<Material> material, const EngineMaterialValues& values) noexcept;
        WG_ENGINE_API void
        set_engine_values(Handle<MaterialInstance> instance, const EngineMaterialValues& values) noexcept;

        /** @brief Remove a material instance after the removal of everything that uses it was applied. */
        WG_ENGINE_API void destroy_material_instance(Handle<MaterialInstance> instance) noexcept;

        [[nodiscard]] WG_ENGINE_API RenderSystemStats get_stats() const noexcept;
        [[nodiscard]] detail::RenderSystemState& get_state() const noexcept { return *m_state; }

    private:
        Allocator&                 m_allocator;
        rhi::Device&               m_device;
        detail::RenderSystemState* m_state = nullptr;
    };

} // namespace wmoge::render
