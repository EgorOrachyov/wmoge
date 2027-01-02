// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../assets/geometry_internal.hpp"
#include "../assets/materials_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>

namespace wmoge::render::detail {

    /** @brief One LOD, submesh and material. Drawn with a single instanced command. */
    struct DrawGroup {
        Handle<Mesh>     mesh;
        Handle<Material> material;
        u32              lod         = 0;
        u32              slot        = 0;
        u32              first_index = 0; ///< Within the LOD, whose place in memory can change.
        u32              index_count = 0;
        bool             is_mirrored = false; ///< Of one-sided materials, which then need another pipeline.
    };

    /** @brief Opaque groups that follow each other in the sorted order and have the same pipelines. */
    struct DrawBatch {
        Handle<Material> material;
        bool             is_mirrored = false;
        u32              first       = 0; ///< Position in the sorted order.
        u32              count       = 0;
    };

    /** @brief All groups of a mesh with certain materials, in the order of its submeshes. */
    struct DrawSet {
        Handle<Mesh> mesh;
        u64          key             = 0;
        u32          first_group     = 0;
        u32          group_count     = 0;
        u32          instance_count  = 0;
        bool         has_transparent = false;
    };

    /** @brief Combinations of meshes and materials in one scene. They change only when new ones appear. */
    class DrawGroups {
    public:
        static constexpr u32 NO_SET               = 0xFFFF'FFFF;
        static constexpr u32 BATCHES_PER_MATERIAL = 2; ///< Normal and mirrored objects.

        DrawGroups(Allocator& allocator, Geometry& geometry, Materials& materials) noexcept;

        Status initialize(rhi::Device& device, const RendererSettings& settings) noexcept;

        /** @brief Return the set for an instance. Instances with the same materials share it. */
        [[nodiscard]] Result<u32> acquire(
            Handle<Mesh>                 mesh,
            Deformation                  deformation,
            bool                         is_mirrored,
            Span<const Handle<Material>> materials
        ) noexcept;
        void release(u32 set) noexcept;

        [[nodiscard]] const DrawSet& get_set(u32 set) const noexcept { return m_sets[set]; }
        [[nodiscard]] const DrawGroup& get_group(u32 group) const noexcept { return m_groups[group]; }

        /** @brief Groups in use, sorted so that neighbors share their pipeline. Opaque and cutout ones come first. */
        [[nodiscard]] Span<const u32> get_sorted_groups() noexcept;

        /** @brief Opaque and cutout groups at the start of the sorted ones. */
        [[nodiscard]] Span<const u32> get_opaque_groups() noexcept { return get_sorted_groups().first(m_opaque_count); }

        /** @brief Materials of the opaque groups in their order. */
        [[nodiscard]] Span<const DrawBatch> get_batches() noexcept;

        /** @brief Buffers for culling on the GPU. */
        struct Buffers {
            PersistentBuffer sets;   ///< First group of each set.
            PersistentBuffer groups; ///< `DrawGroup` of the shaders.
            PersistentBuffer order;  ///< Group at each sorted position.
        };

        [[nodiscard]] const Buffers& get_buffers() const noexcept { return m_buffers; }

        /** @brief Bring the buffers up to date. Return the copied bytes, or nothing if the frame memory is full. */
        [[nodiscard]] Optional<u64> upload(rdg::RenderGraph& graph, const UploadPipelines& pipelines) noexcept;
        void destroy_buffers(rhi::Device& device) noexcept;

        [[nodiscard]] u32 get_set_count() const noexcept { return m_set_count; }
        [[nodiscard]] u32 get_group_count() const noexcept { return m_group_count; }

    private:
        Geometry&         m_geometry;
        Materials&        m_materials;
        HashMap<u64, u32> m_lookup; ///< Key to set.
        Array<DrawSet>    m_sets;
        Array<u32>        m_free_sets;
        Array<DrawGroup>  m_groups;
        RangeAllocator    m_ranges; ///< Places in m_groups.
        Array<u32>        m_sorted;
        Array<DrawBatch>  m_batches;
        Buffers           m_buffers;
        rhi::Device*      m_device       = nullptr;
        u32               m_set_count    = 0;
        u32               m_group_count  = 0;
        u32               m_opaque_count = 0;
        bool              m_is_sorted    = true;
        bool              m_is_uploaded  = true;
    };

} // namespace wmoge::render::detail
