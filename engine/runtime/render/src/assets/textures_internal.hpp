// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>
#include <wmoge/render/texture_data.hpp>
#include <wmoge/rhi/uploader.hpp>

namespace wmoge::render::detail {

    /** @brief Replacement of a texture by one with other mips, which takes several frames. */
    struct TextureChange {
        enum class Stage : u8 {
            Copy,      ///< The next frame copies the mips that both textures have.
            Copied,    ///< Frames that use the new texture on the graphics queue may still run.
            Uploading, ///< The uploader owns it.
            Uploaded,
            Failed,
        };

        Handle<Texture>    owner; ///< Null if only the end of the upload is missing.
        rhi::TextureHandle texture;
        u32                first_mip = 0;
        u32                frame     = 0; ///< In which the mips were copied.
        Stage              stage     = Stage::Copy;
    };

    struct TextureRecord {
        TextureDesc           desc;
        rhi::TextureHandle    texture;       ///< Null until the base part is loaded.
        u32                   first_mip = 0; ///< Largest one of `texture`.
        Handle<TextureChange> change;
        rhi::StagingHandle    block; ///< Data of the next part, already copied by a background task.

        asset::AssetIndex asset        = asset::AssetIndex::Invalid; ///< Invalid for textures made by code.
        f32               wanted_scale = 0.0f;  ///< Largest number of texels across the whole texture needed recently.
        bool              has_changed  = false; ///< Since the materials were updated.

        rdg::TextureRef ref; ///< Valid in the graph of `ref_frame`.
        u32             ref_frame = 0;
    };

    /** @brief Textures with the mips that are loaded, and the samplers that materials use. */
    class Textures {
    public:
        static constexpr usize FILTER_COUNT = 2;
        static constexpr usize WRAP_COUNT   = 3;

        Textures(Allocator& allocator, rhi::Device& device, rhi::Uploader& uploader) noexcept;

        Status initialize(const RendererSettings& settings) noexcept;
        void shutdown() noexcept;

        [[nodiscard]] Result<Handle<Texture>> create_texture(const TextureData& data) noexcept;
        void destroy_texture(Handle<Texture> texture) noexcept;

        /** @brief Reserve an empty texture. Return null if there are too many. */
        [[nodiscard]] Handle<Texture> reserve_texture() noexcept;
        void free_texture(Handle<Texture> texture) noexcept { m_textures.destroy(texture); }

        /** @brief Remove the image and stop all work for it. Nothing may use the texture. */
        void clear_texture(Handle<Texture> texture) noexcept;

        /** @brief Copy a part to staging memory if there is room. Any thread, but only once at a time per texture. */
        void prepare_mips(Handle<Texture> texture, Span<const byte> data) noexcept;

        /**
         * @brief Add mips above the loaded ones. Call it again in later frames until it returns true.
         * @param data Mips from `first_mip` to the largest loaded one.
         */
        [[nodiscard]] Result<bool> load_mips(Handle<Texture> texture, u32 first_mip, Span<const byte> data) noexcept;

        /** @brief Drop the mips above the given one, and everything that is being loaded. */
        void trim_mips(Handle<Texture> texture, u32 first_mip) noexcept;

        [[nodiscard]] TextureRecord& get(Handle<Texture> texture) noexcept { return m_textures.get(texture); }
        [[nodiscard]] TextureRecord* find(Handle<Texture> texture) noexcept { return m_textures.find(texture); }

        /** @brief Return the GPU bytes of a texture. */
        [[nodiscard]] u64 get_memory_size(Handle<Texture> texture) const noexcept;

        /** @brief Return the index for shaders, or that of a replacement while the texture is not loaded. */
        [[nodiscard]] u32 get_shader_index(Handle<Texture> texture, TextureUse use) const noexcept;
        [[nodiscard]] u32 get_sampler_index(TextureFilter filter, TextureWrap wrap) const noexcept;

        [[nodiscard]] rhi::SamplerHandle get_linear_clamp() const noexcept {
            return m_samplers
                [static_cast<usize>(TextureFilter::Linear) * WRAP_COUNT + static_cast<usize>(TextureWrap::Clamp)];
        }

        [[nodiscard]] rhi::SamplerHandle get_linear_repeat() const noexcept {
            return m_samplers
                [static_cast<usize>(TextureFilter::Linear) * WRAP_COUNT + static_cast<usize>(TextureWrap::Repeat)];
        }

        [[nodiscard]] rhi::SamplerHandle get_nearest_clamp() const noexcept {
            return m_samplers
                [static_cast<usize>(TextureFilter::Nearest) * WRAP_COUNT + static_cast<usize>(TextureWrap::Clamp)];
        }

        [[nodiscard]] rhi::TextureViewHandle get_black_view() const noexcept {
            return m_device.get_default_view(m_black);
        }

        /** @brief Return a loaded texture in the current graph. Scenes can share it. */
        [[nodiscard]] rdg::TextureRef import(rdg::RenderGraph& graph, Handle<Texture> texture) noexcept;

        /** @brief Neutral inputs of passes in the current graph, one pixel large. */
        [[nodiscard]] rdg::TextureRef get_white() const noexcept { return m_white_ref; }
        [[nodiscard]] rdg::TextureRef get_black() const noexcept { return m_black_ref; }

        /** @brief Textures of other types that replace missing ones. Shaders must not read them. */
        [[nodiscard]] rdg::TextureRef get_empty_volume() const noexcept { return m_volume_ref; }
        [[nodiscard]] rdg::TextureRef get_empty_cubemaps() const noexcept { return m_cubemaps_ref; }
        [[nodiscard]] rdg::TextureRef get_empty_cubemap() const noexcept { return m_cubemap_ref; }
        [[nodiscard]] rhi::TextureHandle get_empty_cubemap_texture() const noexcept { return m_cubemap; }

        /** @brief Continue all changes. Textures marked with `has_changed` need new indices in the same frame. */
        void update(rdg::RenderGraph& graph, u32 frame) noexcept;

        /** @brief Return whether any texture has a new index, and forget it. */
        [[nodiscard]] bool take_changed() noexcept;
        void clear_changed() noexcept;

        template<typename F>
        void for_each_texture(F&& visit) {
            m_textures.for_each([&](Handle<Texture>, TextureRecord& texture) { visit(texture); });
        }

        [[nodiscard]] u32 get_texture_count() const noexcept { return static_cast<u32>(m_textures.size()); }
        [[nodiscard]] u32 get_change_count() const noexcept { return static_cast<u32>(m_changes.size()); }

    private:
        struct RetiredTexture {
            rhi::TextureHandle texture;
            u32                frame = 0;
        };

        [[nodiscard]] Result<rhi::TextureHandle>
        create_image(const TextureDesc& desc, u32 first_mip, u32 end_mip) noexcept;
        [[nodiscard]] Status upload(TextureRecord& record, TextureChange& change, Span<const byte> data) noexcept;
        void add_copy_pass(rdg::RenderGraph& graph, TextureChange& change) noexcept;
        void import_replacements(rdg::RenderGraph& graph) noexcept;
        void finish_change(Handle<TextureChange> change) noexcept;
        void cancel_change(TextureRecord& record) noexcept;
        void cancel_block(TextureRecord& record) noexcept;
        void retire(rhi::TextureHandle texture) noexcept;
        void collect_uploads() noexcept;

    private:
        Allocator&                          m_allocator;
        rhi::Device&                        m_device;
        rhi::Uploader&                      m_uploader;
        rhi::CompletionQueue                m_completions;
        BoundedPool<TextureRecord, Texture> m_textures;
        BoundedPool<TextureChange>          m_changes;
        Array<RetiredTexture>               m_retired;
        rhi::TextureHandle                  m_white; ///< Replaces missing textures.
        rhi::TextureHandle                  m_black;
        rhi::TextureHandle                  m_flat; ///< Replaces missing normal maps.
        rhi::TextureHandle                  m_volume;
        rhi::TextureHandle                  m_cubemaps;
        rhi::TextureHandle                  m_cubemap;
        rdg::TextureRef                     m_white_ref;
        rdg::TextureRef                     m_black_ref;
        rdg::TextureRef                     m_volume_ref;
        rdg::TextureRef                     m_cubemaps_ref;
        rdg::TextureRef                     m_cubemap_ref;
        rhi::SamplerHandle                  m_samplers[FILTER_COUNT * WRAP_COUNT];
        u32                                 m_frame        = 0;
        bool                                m_has_changed  = false;
        bool                                m_needs_clear  = true; ///< The replacements have no contents yet.
        bool                                m_is_available = false;
    };

} // namespace wmoge::render::detail
