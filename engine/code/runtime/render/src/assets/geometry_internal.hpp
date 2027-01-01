// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "../scene/record_upload_internal.hpp"
#include "range_allocator_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/math/geometry.hpp>
#include <wmoge/render/mesh_data.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>

namespace wmoge::render::detail {

    /** @brief Buffers shared by all meshes. */
    enum class GeometryStream : u8 {
        Positions,
        Attributes,
        Indices,
        Count,
    };

    inline constexpr usize GEOMETRY_STREAM_COUNT = static_cast<usize>(GeometryStream::Count);

    /** @brief Part of one stream in blocks. Uploads copy whole blocks. */
    struct GeometryRange {
        static constexpr u32 BLOCK_SIZE = 64; ///< Bytes.

        u32 first_block = 0;
        u32 block_count = 0;
    };

    struct MeshSubmesh {
        u32 first_index = 0; ///< In the shared index buffer.
        u32 index_count = 0;
        u32 slot        = 0;
    };

    struct MeshLod {
        f32           screen_size     = 1.0f;
        u32           first_submesh   = 0; ///< Among the submeshes of all LODs.
        u32           submesh_count   = 0;
        u32           first_vertex    = 0; ///< In the shared positions.
        u32           first_attribute = 0; ///< Bytes in the shared attributes.
        GeometryRange ranges[GEOMETRY_STREAM_COUNT];
    };

    struct MeshRecord {
        VertexFormat format = VertexFormat::Static;
        Aabb         bounds;
        Sphere       sphere;
        u32          slot_count       = 0;
        u32          lod_count        = 0;
        u32          submesh_count    = 0;
        u32          first_loaded_lod = 0; ///< Equal to lod_count until the coarsest LOD is on the GPU.
        u32          instance_count   = 0; ///< In all scenes.
        MeshLod      lods[MeshData::MAX_LODS];
        MeshSubmesh* submeshes = nullptr;
    };

    /** @brief Data of one LOD on its way to the GPU. The bytes follow in the same allocation. */
    struct GeometryUpload {
        GeometryUpload* next = nullptr;
        Handle<Mesh>    mesh;
        u32             lod = 0;
        u32             offsets[GEOMETRY_STREAM_COUNT]{}; ///< Bytes from the start of the data.
        u32             copied[GEOMETRY_STREAM_COUNT]{};  ///< Finished blocks.
        byte*           data = nullptr;
    };

    /** @brief Vertices and indices of all meshes in large shared buffers. */
    class Geometry {
    public:
        Geometry(Allocator& allocator, rhi::Device& device) noexcept;

        Status initialize(const RendererSettings& settings) noexcept;
        void shutdown() noexcept;

        [[nodiscard]] Result<Handle<Mesh>> create_mesh(const MeshData& data) noexcept;
        void destroy_mesh(Handle<Mesh> mesh) noexcept;

        [[nodiscard]] MeshRecord& get(Handle<Mesh> mesh) noexcept { return m_meshes.get(mesh); }
        [[nodiscard]] const MeshRecord* find(Handle<Mesh> mesh) const noexcept { return m_meshes.find(mesh); }

        /** @brief Copy waiting data within the budget. Return the remaining bytes of the budget. */
        u64 update(rdg::RenderGraph& graph, const UploadPipelines& pipelines, u64 budget, u32 frame) noexcept;

        [[nodiscard]] const PersistentBuffer& get_buffer(GeometryStream stream) const noexcept {
            return m_buffers[static_cast<usize>(stream)];
        }

        [[nodiscard]] u32 get_mesh_count() const noexcept { return static_cast<u32>(m_meshes.size()); }
        [[nodiscard]] u64 get_used_memory() const noexcept;
        [[nodiscard]] u64 get_waiting_bytes() const noexcept { return m_waiting_bytes; }

    private:
        /** @brief Ranges of a removed LOD that the GPU may still read. */
        struct RetiredLod {
            GeometryRange ranges[GEOMETRY_STREAM_COUNT];
            u32           frame = 0;
        };

        Status allocate_lod(const MeshData& data, u32 lod, MeshRecord& mesh) noexcept;
        Status enqueue_lod(Handle<Mesh> handle, const MeshLodData& data, u32 lod, const MeshRecord& mesh) noexcept;
        void release_lod(const MeshLod& lod) noexcept;
        void free_ranges(const GeometryRange* ranges) noexcept;
        void discard_uploads(Handle<Mesh> mesh) noexcept;
        void release_retired(u32 frame) noexcept;

    private:
        Allocator&                    m_allocator;
        rhi::Device&                  m_device;
        BoundedPool<MeshRecord, Mesh> m_meshes;
        PersistentBuffer              m_buffers[GEOMETRY_STREAM_COUNT];
        RangeAllocator                m_ranges[GEOMETRY_STREAM_COUNT];
        Array<RetiredLod>             m_retired; ///< In the order of removal.
        GeometryUpload*               m_first_upload  = nullptr;
        GeometryUpload*               m_last_upload   = nullptr;
        u64                           m_waiting_bytes = 0;
        u32                           m_frame         = 0;
    };

} // namespace wmoge::render::detail
