// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../scene/record_upload_internal.hpp"
#include "range_allocator_internal.hpp"

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/math/geometry.hpp>
#include <wmoge/render/mesh_data.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>

namespace wmoge::render::detail {

    /** @brief Part of one stream in blocks. Uploads copy whole blocks. */
    struct GeometryRange {
        u32 first_block = 0;
        u32 block_count = 0;
    };

    struct LodRecord {
        f32           screen_size     = 1.0f;
        u32           first_submesh   = 0; ///< Among the submeshes of all LODs.
        u32           submesh_count   = 0;
        u32           vertex_count    = 0;
        u32           index_count     = 0;
        u32           first_vertex    = 0; ///< In the shared positions.
        u32           first_attribute = 0; ///< Bytes in the shared attributes.
        u32           first_index     = 0; ///< In the shared indices.
        GeometryRange ranges[GEOMETRY_STREAM_COUNT];

        [[nodiscard]] bool has_memory() const noexcept { return ranges[0].block_count > 0; }
    };

    struct MeshRecord {
        VertexFormat format = VertexFormat::Static;
        Sphere       sphere;
        u32          slot_count       = 0;
        u32          lod_count        = 0; ///< Zero until the mesh is open.
        u32          submesh_count    = 0;
        u32          first_loaded_lod = 0; ///< Equal to lod_count until the coarsest LOD is on the GPU.
        u32          instance_count   = 0; ///< In all scenes.
        LodRecord    lods[MeshData::MAX_LODS];
        SubmeshData* submeshes = nullptr;

        bool is_changed = false; ///< Since the last upload of its table entry.

        asset::AssetIndex asset      = asset::AssetIndex::Invalid; ///< Invalid for meshes made by code.
        u32               wanted_lod = MeshData::MAX_LODS;         ///< Finest one that any instance needed recently.
    };

    /** @brief Choose the coarsest LOD that is meant for the size on the screen, whether it is loaded or not. */
    [[nodiscard]] inline u32 select_lod(const MeshRecord& mesh, f32 screen_size) noexcept {
        u32 lod = 0;
        while (lod + 1 < mesh.lod_count && screen_size < mesh.lods[lod + 1].screen_size) {
            ++lod;
        }

        return lod;
    }

    /** @brief Everything about a mesh except its vertices and indices. */
    struct GeometryDesc {
        struct Lod {
            f32                     screen_size  = 1.0f;
            u32                     vertex_count = 0;
            u32                     index_count  = 0;
            Span<const SubmeshData> submeshes;
        };

        VertexFormat    format = VertexFormat::Static;
        Aabb            bounds;
        u32             slot_count = 1;
        Span<const Lod> lods;
    };

    /** @brief Data of one LOD on its way to the GPU. */
    struct GeometryUpload {
        GeometryUpload* next = nullptr;
        Handle<Mesh>    mesh;
        u32             lod = 0;
        u32             offsets[GEOMETRY_STREAM_COUNT]{}; ///< Bytes from the start of the data.
        u32             copied[GEOMETRY_STREAM_COUNT]{};  ///< Finished blocks.
        const byte*     data = nullptr;                   ///< Borrowed, or behind this object.
    };

    /** @brief Vertices and indices of all meshes in large shared buffers. */
    class Geometry {
    public:
        Geometry(Allocator& allocator, rhi::Device& device) noexcept;

        Status initialize(const RendererSettings& settings) noexcept;
        void shutdown() noexcept;

        /** @brief Create a complete mesh from copied data. */
        [[nodiscard]] Result<Handle<Mesh>> create_mesh(const MeshData& data) noexcept;
        void destroy_mesh(Handle<Mesh> mesh) noexcept;

        /** @brief Reserve an empty mesh. Return null if there are too many. */
        [[nodiscard]] Handle<Mesh> reserve_mesh() noexcept;
        void free_mesh(Handle<Mesh> mesh) noexcept;

        /** @brief Describe an empty mesh without loading any LOD. */
        Status open_mesh(Handle<Mesh> mesh, const GeometryDesc& desc) noexcept;

        /** @brief Remove all LODs and the description. Nothing may use the mesh. */
        void close_mesh(Handle<Mesh> mesh) noexcept;

        /**
         * @brief Reserve memory for one LOD and start its upload. Load coarse ones first.
         * @param data Streams as in GeometryLayout. Without a copy, they stay valid until the LOD is loaded or removed.
         */
        Status load_lod(Handle<Mesh> mesh, u32 lod, Span<const byte> data) noexcept;

        /** @brief Remove all LODs finer than the given one and stop their uploads. */
        void trim_lods(Handle<Mesh> mesh, u32 first_lod) noexcept;

        [[nodiscard]] MeshRecord& get(Handle<Mesh> mesh) noexcept { return m_meshes.get(mesh); }
        [[nodiscard]] const MeshRecord* find(Handle<Mesh> mesh) const noexcept { return m_meshes.find(mesh); }

        /** @brief Return whether memory becomes free within a few frames without any other change. */
        [[nodiscard]] bool has_retired_memory() const noexcept { return !m_retired.empty(); }

        /** @brief Copy waiting data within the budget. Return the remaining bytes of the budget. */
        u64 update(rdg::RenderGraph& graph, const UploadPipelines& pipelines, u64 budget, u32 frame) noexcept;

        template<typename F>
        void for_each_mesh(F&& visit) {
            m_meshes.for_each([&](Handle<Mesh>, MeshRecord& mesh) { visit(mesh); });
        }

        [[nodiscard]] const PersistentBuffer& get_buffer(GeometryStream stream) const noexcept {
            return m_buffers[static_cast<usize>(stream)];
        }

        /** @brief Table of `MeshEntry` for culling on the GPU. */
        [[nodiscard]] const PersistentBuffer& get_mesh_buffer() const noexcept { return m_mesh_buffer; }

        [[nodiscard]] u32 get_mesh_count() const noexcept { return static_cast<u32>(m_meshes.size()); }
        [[nodiscard]] u64 get_used_memory() const noexcept;
        [[nodiscard]] u64 get_waiting_bytes() const noexcept { return m_waiting_bytes; }

    private:
        /** @brief Ranges of a removed LOD that the GPU may still read. */
        struct RetiredLod {
            GeometryRange ranges[GEOMETRY_STREAM_COUNT];
            u32           frame = 0;
        };

        Status allocate_lod(const GeometryLayout& layout, LodRecord& lod) noexcept;
        Status enqueue_lod(
            Handle<Mesh>          handle,
            u32                   lod,
            const GeometryLayout& layout,
            const byte*           data,
            GeometryUpload*&      out_upload,
            usize                 extra_size = 0
        ) noexcept;
        void release_lod(LodRecord& lod) noexcept;
        void free_ranges(const GeometryRange* ranges) noexcept;
        void discard_uploads(Handle<Mesh> mesh, u32 end_lod) noexcept;
        void release_retired(u32 frame) noexcept;

        /** @brief Note a change of anything that the mesh table contains. */
        void mark_changed(Handle<Mesh> mesh) noexcept;
        void upload_data(rdg::RenderGraph& graph, const UploadPipelines& pipelines, u64& budget) noexcept;
        void upload_table(rdg::RenderGraph& graph, const UploadPipelines& pipelines) noexcept;

    private:
        Allocator&                    m_allocator;
        rhi::Device&                  m_device;
        BoundedPool<MeshRecord, Mesh> m_meshes;
        PersistentBuffer              m_buffers[GEOMETRY_STREAM_COUNT];
        RangeAllocator                m_ranges[GEOMETRY_STREAM_COUNT];
        PersistentBuffer              m_mesh_buffer;
        Array<RetiredLod>             m_retired; ///< In the order of removal.
        Array<Handle<Mesh>>           m_changed; ///< Meshes whose table entry is old.
        GeometryUpload*               m_first_upload  = nullptr;
        GeometryUpload*               m_last_upload   = nullptr;
        u64                           m_waiting_bytes = 0;
        u32                           m_frame         = 0;
    };

} // namespace wmoge::render::detail
