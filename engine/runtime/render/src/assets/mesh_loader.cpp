// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "mesh_loader_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        [[nodiscard]] Handle<Mesh> get_handle(asset::RawHandle handle) noexcept {
            return asset::to_handle<Mesh>(handle);
        }

        /** @brief Convert the cooked description. Its indices are checked when the mesh is opened. */
        Status open(Geometry& geometry, Handle<Mesh> handle, const MeshDesc& desc) noexcept {
            FixedArray<SubmeshData, MeshData::MAX_SUBMESHES> submeshes;
            GeometryDesc::Lod                                lods[MeshData::MAX_LODS];
            const Span<const MeshLod>                        sources = desc.lods.view();
            if (sources.size() > MeshData::MAX_LODS) {
                return StatusCode::CorruptData;
            }

            for (usize i = 0; i < sources.size(); ++i) {
                const MeshLod& lod   = sources[i];
                const usize    first = submeshes.size();
                if (lod.submeshes.view().size() > MeshData::MAX_SUBMESHES - first) {
                    return StatusCode::CorruptData;
                }

                for (const SubMesh& submesh : lod.submeshes) {
                    submeshes.push_back({
                        .first_index = submesh.first_index,
                        .index_count = submesh.index_count,
                        .slot        = submesh.slot,
                        .uv_density  = submesh.uv_density,
                    });
                }

                lods[i] = {
                    .screen_size  = lod.screen_size,
                    .vertex_count = lod.vertex_count,
                    .index_count  = lod.index_count,
                    .submeshes    = Span<const SubmeshData>(submeshes.data() + first, submeshes.size() - first),
                };
            }

            const Status status = geometry.open_mesh(
                handle,
                {
                    .format     = desc.format,
                    .bounds     = {.min = desc.bounds.min, .max = desc.bounds.max},
                    .slot_count = static_cast<u32>(desc.slots.view().size()),
                    .lods       = Span<const GeometryDesc::Lod>(lods).first(sources.size()),
                }
            );
            return status == StatusCode::InvalidArgument ? Status(StatusCode::CorruptData) : status;
        }

    } // namespace

    asset::RawHandle MeshLoader::reserve(asset::AssetIndex asset) noexcept {
        const Handle<Mesh> handle = m_geometry.reserve_mesh();
        if (!handle) {
            return {};
        }

        m_geometry.get(handle).asset = asset;
        return asset::to_raw_handle(handle);
    }

    Status MeshLoader::prepare(const asset::LoadContext& load) noexcept {
        const auto& desc = load.get_description<MeshDesc>();
        const auto  lods = desc.lods.view();
        if (load.level >= lods.size()) {
            return StatusCode::CorruptData;
        }

        const MeshLod&       lod    = lods[lods.size() - 1 - load.level];
        const GeometryLayout layout = get_geometry_layout(desc.format, lod.vertex_count, lod.index_count);
        if (layout.size == 0 || load.part.size() != layout.size) {
            return StatusCode::CorruptData;
        }

        const auto* const indices = reinterpret_cast<const u32*>(
            load.part.data() + layout.offsets[static_cast<usize>(GeometryStream::Indices)]
        );
        const bool is_valid = std::ranges::all_of(Span<const u32>(indices, lod.index_count), [&](u32 index) {
            return index < lod.vertex_count;
        });
        return is_valid ? StatusCode::Ok : StatusCode::CorruptData;
    }

    Result<asset::LoadStep> MeshLoader::finish(const asset::LoadContext& load) noexcept {
        const Handle<Mesh> handle = get_handle(load.handle);
        const MeshRecord&  mesh   = m_geometry.get(handle);
        if (mesh.lod_count == 0) {
            WG_TRY(open(m_geometry, handle, load.get_description<MeshDesc>()));
        }

        const u32 lod = mesh.lod_count - 1 - load.level;
        if (!mesh.lods[lod].has_memory()) {
            const Status status = m_geometry.load_lod(handle, lod, load.part);
            if (status == StatusCode::OutOfCapacity && m_geometry.has_retired_memory()) {
                return asset::LoadStep::Pending;
            }

            WG_TRY(status);
        }

        return mesh.first_loaded_lod <= lod ? asset::LoadStep::Done : asset::LoadStep::Pending;
    }

    u64 MeshLoader::get_memory_size(asset::RawHandle handle) const noexcept {
        const MeshRecord& mesh = *m_geometry.find(get_handle(handle));
        u64               size = mesh.submesh_count * sizeof(SubmeshData);
        for (u32 i = 0; i < mesh.lod_count; ++i) {
            for (const GeometryRange& range : mesh.lods[i].ranges) {
                size += u64{range.block_count} * GeometryLayout::BLOCK_SIZE;
            }
        }

        return size;
    }

    void MeshLoader::trim(asset::RawHandle handle, u32 level) noexcept {
        const u32 lod_count = m_geometry.get(get_handle(handle)).lod_count;
        if (level < lod_count) {
            m_geometry.trim_lods(get_handle(handle), lod_count - 1 - level);
        }
    }

    void MeshLoader::unload(asset::RawHandle handle) noexcept {
        m_geometry.close_mesh(get_handle(handle));
    }

    void MeshLoader::free_slot(asset::RawHandle handle) noexcept {
        m_geometry.free_mesh(get_handle(handle));
    }

} // namespace wmoge::render::detail
