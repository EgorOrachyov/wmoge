// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/debug_ui/debug_menu.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/debug_view.hpp>
#include <wmoge/render/effects.generated.hpp>
#include <wmoge/render/material.generated.hpp>
#include <wmoge/render/mesh_data.hpp>
#include <wmoge/render/render_scene.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/renderer.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>
#include <wmoge/render/screen_effect.generated.hpp>
#include <wmoge/render/texture_data.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/uploader.hpp>

namespace wmoge::asset {
    class AssetSystem;
    class LoaderRegistry;
} // namespace wmoge::asset

namespace wmoge::render {

    struct UpscalerType;

    struct RenderSystemDesc {
        RendererSettings settings;
        /** @brief Source of the fields marked `live`, read in every frame. They come from `settings` without it. */
        const RendererSettings* live_settings = nullptr;
        Span<const byte>        shaders; ///< Library `engine.wgshaders`. Borrowed until shutdown. Aligned to 8 bytes.
        MaterialPasses          passes =
            MaterialPass::Depth | MaterialPass::GBuffer | MaterialPass::Forward | MaterialPass::Transparent;
    };

    /**
     * @brief Return the material passes that the named renderers of the engine need, or all for an empty list.
     * Cooking and RenderSystemDesc use the `renderers` of a project.
     */
    [[nodiscard]] WG_ENGINE_API Result<MaterialPasses> get_material_passes(Span<const StringView> renderers) noexcept;

    /** @brief Return the memory for `rhi::DeviceDesc::frame_data_size` that is enough for these limits. */
    [[nodiscard]] WG_ENGINE_API u64 get_frame_data_size(const RendererSettings& settings) noexcept;

#if WG_ENABLE_NON_RETAIL
    struct DebugUiContext {
        rdg::RenderGraph&               graph;
        rdg::TextureRef                 target; ///< Window, or the game view of an editor.
        RenderTarget                    size;   ///< Size and format of the target.
        Span<const debug_ui::DebugQuad> quads;
    };
#endif

    /** @brief Material that uses the surface shader of the engine. */
    struct EngineMaterialDesc {
        BlendMode    blend     = BlendMode::Opaque;
        ShadingModel shading   = ShadingModel::Lit;
        bool         two_sided = false;
    };

    /** @brief Values of one instance of the engine material. */
    struct EngineMaterialValues {
        Color base_color      = {1.0f, 1.0f, 1.0f, 1.0f}; ///< Alpha is the opacity.
        f32   roughness       = 0.5f;
        f32   metallic        = 0.0f;
        f32   specular        = 0.5f;
        Color emission        = {0.0f, 0.0f, 0.0f}; ///< Nits.
        f32   cutout_value    = 0.5f;
        f32   normal_strength = 1.0f;
        bool  sparkles        = false; ///< Parts with emission look like bright lamps in a lens.

        // Textures are multiplied with the values above. Null has no effect.
        Handle<Texture> base_color_texture; ///< Alpha is the opacity.
        Handle<Texture> normal_texture;     ///< Green points up, as in glTF.
        Handle<Texture> surface_texture;    ///< Occlusion, roughness and metallic in red, green and blue, as in glTF.
        Handle<Texture> emission_texture;
        TextureFilter   filter = TextureFilter::Linear;
        TextureWrap     wrap   = TextureWrap::Repeat;
    };

    /** @brief Baked light of one volume in the form of the asset `LightProbes`. */
    struct LightProbesData {
        Vec3u            counts; ///< Probes along the axes of the volume.
        Span<const u8>   groups; ///< In ascending order.
        Span<const byte> values;
    };

    /** @brief Differences between an instance and its material. */
    struct MaterialOverrides {
        struct Parameter {
            StringId name;
            Vec4     value; ///< Parameters with fewer numbers ignore the others.
        };

        struct TextureSlot {
            StringId        name;
            Handle<Texture> texture; ///< Null selects a neutral color.
        };

        Span<const Parameter>   parameters;
        Span<const TextureSlot> textures;
    };

    struct RenderSystemStats {
        u32 mesh_count              = 0;
        u32 texture_count           = 0;
        u32 changing_textures       = 0; ///< Loading, or between two numbers of mips.
        u32 material_count          = 0;
        u32 material_instance_count = 0;
        u64 geometry_memory         = 0; ///< Bytes in use.
        u64 waiting_bytes           = 0; ///< Geometry that waits for the upload budget.
        u64 uploaded_bytes          = 0; ///< In the last frame, without scenes.
    };

    /** @brief Main view, for which meshes and textures load their details. */
    struct StreamingView {
        SceneHandle scene;
        Camera      camera;
        u32         height = 0; ///< Pixels.
    };

    /**
     * @brief Owns everything that all scenes and renderers share: geometry, materials and pipelines.
     *
     * A frame calls begin_frame, applies the packets of all scenes, then renders. The uploader has to be flushed once
     * per frame and published before the command buffers of the graph.
     *
     * @par Thread safety
     * Use from one thread at a time. Writers of packets are the exception.
     */
    class RenderSystem {
    public:
        WG_ENGINE_API RenderSystem(Allocator& allocator, rhi::Device& device, rhi::Uploader& uploader) noexcept;
        WG_ENGINE_API ~RenderSystem();

        RenderSystem(const RenderSystem&)            = delete;
        RenderSystem& operator=(const RenderSystem&) = delete;

        /** @brief Reserve all memory and create the engine pipelines. */
        WG_ENGINE_API Status initialize(const RenderSystemDesc& desc) noexcept;

        /** @brief Destroy everything, including remaining scenes and renderers. The destructor does the same. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Upload shared data. Call it once per graph before scenes and renderers use it. */
        WG_ENGINE_API Status begin_frame(rdg::RenderGraph& graph) noexcept;

        /** @brief Let meshes, textures, materials and their instances load. Unload them all before the shutdown. */
        WG_ENGINE_API Status add_loaders(asset::LoaderRegistry& loaders) noexcept;

        /** @brief Check a part of the instances to find the levels of their assets that are worth loading. */
        WG_ENGINE_API void update_streaming(const StreamingView& view) noexcept;

        /** @brief Ask for the levels found by update_streaming. Main thread, while no other uses the assets. */
        WG_ENGINE_API void apply_streaming(asset::AssetSystem& assets) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<SceneHandle> create_scene() noexcept;
        WG_ENGINE_API void destroy_scene(SceneHandle scene) noexcept;
        [[nodiscard]] WG_ENGINE_API RenderScene& get_scene(SceneHandle scene) noexcept;

        /** @brief Exchange the packets of all scenes between frames. */
        WG_ENGINE_API void swap_packets() noexcept;

        /** @brief Apply the packets of all scenes after begin_frame, even if nothing is drawn. */
        WG_ENGINE_API Status apply_packets(rdg::RenderGraph& graph) noexcept;

#if WG_ENABLE_NON_RETAIL
        /** @brief Image that main renderers show instead of the normal one. Change it between frames. */
        [[nodiscard]] WG_ENGINE_API DebugViewDesc& get_debug_view() noexcept;
        [[nodiscard]] WG_ENGINE_API const VisibilityCounters& get_visibility() const noexcept;
        [[nodiscard]] WG_ENGINE_API const LightCounters& get_light_counters() const noexcept;
        [[nodiscard]] WG_ENGINE_API const EffectCounters& get_effect_counters() const noexcept;

        /** @brief Add a pass that draws the debug UI over a finished image. Without quads, there is none. */
        WG_ENGINE_API Status render_debug_ui(const DebugUiContext& context) noexcept;
#endif

        /** @brief Add an implementation of Renderer. `preview` already exists. */
        WG_ENGINE_API Status add_renderer_type(StringId name, RendererFactory factory) noexcept;

        /** @brief Let renderers that are created later offer `AntiAliasing::Fsr`. */
        WG_ENGINE_API void set_upscaler(const UpscalerType& type) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<RendererHandle> create_renderer(const RendererDesc& desc) noexcept;
        WG_ENGINE_API void destroy_renderer(RendererHandle renderer) noexcept;
        [[nodiscard]] WG_ENGINE_API Renderer& get_renderer(RendererHandle renderer) noexcept;

        /** @brief Copy a mesh. Instances can use it at once and appear when its upload has finished. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<Mesh>> create_mesh(const MeshData& data) noexcept;

        /** @brief Remove a mesh after the removal of all its instances was applied. */
        WG_ENGINE_API void destroy_mesh(Handle<Mesh> mesh) noexcept;

        /** @brief Copy a texture. Materials can use it at once and show it when its upload has finished. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<Texture>> create_texture(const TextureData& data) noexcept;

        /** @brief Remove a texture after all materials that use it. */
        WG_ENGINE_API void destroy_texture(Handle<Texture> texture) noexcept;

        /** @brief Create the pipelines of a material. This takes long, so never do it during a game. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<Material>>
        create_engine_material(const EngineMaterialDesc& desc) noexcept;

        /** @brief Remove a material after all its instances. */
        WG_ENGINE_API void destroy_material(Handle<Material> material) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<Handle<MaterialInstance>>
        create_engine_instance(Handle<Material> material, const EngineMaterialValues& values) noexcept;
        WG_ENGINE_API void
        set_engine_values(Handle<MaterialInstance> instance, const EngineMaterialValues& values) noexcept;

        /**
         * @brief Create a material from cooked data instead of loading it as an asset.
         * @param desc Contains the handles of its textures. Must stay valid until the material is destroyed.
         */
        [[nodiscard]] WG_ENGINE_API Result<Handle<Material>>
        create_material(const MaterialDesc& desc, Span<const byte> library) noexcept;

        /** @brief Create an instance from cooked data that contains the handles of its material and textures. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<MaterialInstance>>
        create_material_instance(const MaterialInstanceDesc& desc) noexcept;

        /** @brief Create an instance of a loaded material. Return NotFound for an override with an unknown name. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<MaterialInstance>>
        create_material_instance(Handle<Material> material, const MaterialOverrides& overrides = {}) noexcept;

        /** @brief Remove a material instance after the removal of everything that uses it was applied. */
        WG_ENGINE_API void destroy_material_instance(Handle<MaterialInstance> instance) noexcept;

        /** @brief Copy baked light. Volumes can use it at once and shine when its upload has finished. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<LightProbes>>
        create_light_probes(const LightProbesData& data) noexcept;

        /** @brief Remove baked light after the removal of all volumes that use it was applied. */
        WG_ENGINE_API void destroy_light_probes(Handle<LightProbes> probes) noexcept;

        /** @brief Create a decal asset with textures of `create_texture`. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<Decal>> create_decal(const DecalDesc& desc) noexcept;
        WG_ENGINE_API void destroy_decal(Handle<Decal> decal) noexcept;

        /** @brief Create a lens flare asset with up to 16 elements. */
        [[nodiscard]] WG_ENGINE_API Result<Handle<LensFlare>>
        create_lens_flare(Span<const FlareElement> elements) noexcept;
        WG_ENGINE_API void destroy_lens_flare(Handle<LensFlare> flare) noexcept;

        /**
         * @brief Create a screen effect from a cooked library.
         * @param desc Must stay valid until the effect is destroyed.
         */
        [[nodiscard]] WG_ENGINE_API Result<Handle<ScreenEffect>>
        create_screen_effect(const ScreenEffectDesc& desc, Span<const byte> library) noexcept;
        WG_ENGINE_API void destroy_screen_effect(Handle<ScreenEffect> effect) noexcept;

        [[nodiscard]] WG_ENGINE_API RenderSystemStats get_stats() const noexcept;
        [[nodiscard]] detail::RenderSystemState& get_state() const noexcept { return *m_state; }

    private:
        Allocator&                 m_allocator;
        rhi::Device&               m_device;
        rhi::Uploader&             m_uploader;
        detail::RenderSystemState* m_state = nullptr;
    };

} // namespace wmoge::render
