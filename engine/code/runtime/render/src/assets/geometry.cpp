// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "geometry_internal.hpp"

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wmoge::render {

    namespace {

        [[nodiscard]] u32 pack_snorm16(f32 value) noexcept {
            return static_cast<u32>(static_cast<i32>(std::lround(std::clamp(value, -1.0f, 1.0f) * 32767.0f))) & 0xFFFFu;
        }

        [[nodiscard]] f32 wrap_octahedral(f32 value, f32 sign) noexcept {
            return (1.0f - std::abs(value)) * (sign >= 0.0f ? 1.0f : -1.0f);
        }

    } // namespace

    u32 pack_normal(const Vec3& normal) noexcept {
        const f32 scale = 1.0f / (std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z));
        f32       x     = normal.x * scale;
        f32       y     = normal.y * scale;
        if (normal.z < 0.0f) {
            const f32 wrapped = wrap_octahedral(y, x);
            y                 = wrap_octahedral(x, y);
            x                 = wrapped;
        }

        return pack_snorm16(x) | (pack_snorm16(y) << 16);
    }

    u32 pack_tangent(const Vec4& tangent) noexcept {
        return (pack_normal(tangent.xyz()) & ~1u) | (tangent.w < 0.0f ? 1u : 0u);
    }

} // namespace wmoge::render

namespace wmoge::render::detail {

    namespace {

        constexpr u32 BLOCK_SIZE     = GeometryRange::BLOCK_SIZE;
        constexpr u32 VERTEX_UNIT    = 16; ///< Vertices. Their positions fill whole blocks.
        constexpr u32 RETIRED_FRAMES = 4;  ///< More than any device keeps in flight.

        constexpr StringView BUFFER_NAMES[GEOMETRY_STREAM_COUNT] = {"positions", "attributes", "indices"};

        /** @brief Parts of the geometry memory, chosen for 16 bytes of attributes and about five indices per vertex. */
        constexpr u64 STREAM_SHARES[GEOMETRY_STREAM_COUNT] = {25, 35, 40};

        [[nodiscard]] u32 get_block_count(u64 bytes) noexcept {
            return static_cast<u32>((bytes + BLOCK_SIZE - 1) / BLOCK_SIZE);
        }

        /** @brief Check everything that would otherwise read outside of the data. */
        [[nodiscard]] bool is_valid_mesh(const MeshData& data) noexcept {
            if (data.lods.empty() || data.lods.size() > MeshData::MAX_LODS || data.slot_count == 0
                || data.slot_count > MeshData::MAX_SLOTS || data.bounds.is_empty()) {
                return false;
            }

            usize submesh_count = 0;
            for (const MeshLodData& lod : data.lods) {
                const usize vertex_count = lod.positions.size();
                submesh_count += lod.submeshes.size();
                if (vertex_count == 0 || lod.submeshes.empty() || lod.indices.empty()
                    || lod.attributes.size() != vertex_count * get_attribute_size(data.format)
                    || std::ranges::any_of(lod.indices, [&](u32 index) { return index >= vertex_count; })) {
                    return false;
                }

                for (const SubmeshData& submesh : lod.submeshes) {
                    if (submesh.slot >= data.slot_count || submesh.index_count == 0 || submesh.index_count % 3 != 0
                        || submesh.first_index > lod.indices.size()
                        || submesh.index_count > lod.indices.size() - submesh.first_index) {
                        return false;
                    }
                }
            }

            return submesh_count <= MeshData::MAX_SUBMESHES;
        }

    } // namespace

    Geometry::Geometry(Allocator& allocator, rhi::Device& device) noexcept
        : m_allocator(allocator),
          m_device(device),
          m_meshes(allocator),
          m_ranges{RangeAllocator(allocator), RangeAllocator(allocator), RangeAllocator(allocator)},
          m_retired(allocator) {}

    Status Geometry::initialize(const RendererSettings& settings) noexcept {
        WG_TRY(m_meshes.try_reserve(settings.max_meshes, WG_ALLOC_META("render meshes")));
        WG_TRY(m_retired.try_reserve(settings.max_meshes, WG_ALLOC_META("render meshes")));

        const u64 memory = u64{settings.geometry_memory_mb} * 1024 * 1024;
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            // Positions need whole units of three blocks.
            const u64 size = memory * STREAM_SHARES[i] / 100 / (3 * BLOCK_SIZE) * (3 * BLOCK_SIZE);
            if (size > m_device.get_caps().max_buffer_range) {
                WG_LOG_ERROR(
                    LOG_RENDER,
                    "The GPU cannot bind render.geometry_memory_mb = {}",
                    settings.geometry_memory_mb
                );
                return StatusCode::Unsupported;
            }

            const auto usage =
                i == static_cast<usize>(GeometryStream::Indices) ? rhi::BufferUsage::Index : Flags<rhi::BufferUsage>();
            WG_TRY(m_buffers[i].create(m_device, BUFFER_NAMES[i], size, usage));
            WG_TRY(
                m_ranges[i].initialize(static_cast<u32>(size / BLOCK_SIZE), settings.max_meshes * MeshData::MAX_LODS)
            );
        }

        return StatusCode::Ok;
    }

    void Geometry::shutdown() noexcept {
        while (m_first_upload != nullptr) {
            m_allocator.deallocate(std::exchange(m_first_upload, m_first_upload->next));
        }

        m_last_upload = nullptr;
        m_meshes.for_each([&](Handle<Mesh>, MeshRecord& mesh) { m_allocator.deallocate(mesh.submeshes); });
        m_meshes.release();
        for (PersistentBuffer& buffer : m_buffers) {
            buffer.destroy(m_device);
        }
    }

    Result<Handle<Mesh>> Geometry::create_mesh(const MeshData& data) noexcept {
        if (!is_valid_mesh(data)) {
            return StatusCode::InvalidArgument;
        }

        const Handle<Mesh> handle = m_meshes.try_emplace();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many meshes. Raise render.max_meshes");
            return StatusCode::OutOfCapacity;
        }

        MeshRecord& mesh      = m_meshes.get(handle);
        mesh.format           = data.format;
        mesh.bounds           = data.bounds;
        mesh.sphere.center    = (data.bounds.min + data.bounds.max) * 0.5f;
        mesh.sphere.radius    = math::length(data.bounds.max - mesh.sphere.center);
        mesh.slot_count       = data.slot_count;
        mesh.lod_count        = static_cast<u32>(data.lods.size());
        mesh.first_loaded_lod = mesh.lod_count;
        for (const MeshLodData& lod : data.lods) {
            mesh.submesh_count += static_cast<u32>(lod.submeshes.size());
        }

        mesh.submeshes =
            try_allocate_storage<MeshSubmesh>(m_allocator, mesh.submesh_count, WG_ALLOC_META("render meshes"));
        Status status = mesh.submeshes != nullptr ? StatusCode::Ok : StatusCode::OutOfMemory;
        u32    first  = 0;
        for (u32 i = 0; i < mesh.lod_count && status; ++i) {
            mesh.lods[i].screen_size   = data.lods[i].screen_size;
            mesh.lods[i].first_submesh = first;
            mesh.lods[i].submesh_count = static_cast<u32>(data.lods[i].submeshes.size());
            first += mesh.lods[i].submesh_count;
            status = allocate_lod(data, i, mesh);
        }

        // The coarsest LOD comes first, so the mesh appears early.
        for (u32 i = mesh.lod_count; i-- > 0 && status;) {
            status = enqueue_lod(handle, data.lods[i], i, mesh);
        }

        if (!status) {
            destroy_mesh(handle);
            return status;
        }

        return handle;
    }

    Status Geometry::allocate_lod(const MeshData& data, u32 lod, MeshRecord& mesh) noexcept {
        const MeshLodData& source                        = data.lods[lod];
        MeshLod&           target                        = mesh.lods[lod];
        const u64          units                         = (source.positions.size() + VERTEX_UNIT - 1) / VERTEX_UNIT;
        const u32          counts[GEOMETRY_STREAM_COUNT] = {
            static_cast<u32>(units * VERTEX_UNIT * sizeof(Vec3) / BLOCK_SIZE),
            get_block_count(source.attributes.size()),
            get_block_count(source.indices.size_bytes()),
        };
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            const u32 first_block = m_ranges[i].allocate(counts[i]);
            if (first_block == RangeAllocator::NO_RANGE) {
                WG_LOG_ERROR(LOG_RENDER, "The geometry memory is full. Raise render.geometry_memory_mb");
                return StatusCode::OutOfCapacity;
            }

            target.ranges[i] = {.first_block = first_block, .block_count = counts[i]};
        }

        target.first_vertex    = target.ranges[0].first_block / 3 * VERTEX_UNIT;
        target.first_attribute = target.ranges[1].first_block * BLOCK_SIZE;
        const u32 first_index  = target.ranges[2].first_block * (BLOCK_SIZE / sizeof(u32));
        for (u32 i = 0; i < target.submesh_count; ++i) {
            const SubmeshData& submesh = source.submeshes[i];
            std::construct_at(
                mesh.submeshes + target.first_submesh + i,
                MeshSubmesh{
                    .first_index = first_index + submesh.first_index,
                    .index_count = submesh.index_count,
                    .slot        = submesh.slot,
                }
            );
        }

        return StatusCode::Ok;
    }

    Status
    Geometry::enqueue_lod(Handle<Mesh> handle, const MeshLodData& data, u32 lod, const MeshRecord& mesh) noexcept {
        const Span<const byte> sources[GEOMETRY_STREAM_COUNT] = {
            std::as_bytes(data.positions),
            data.attributes,
            std::as_bytes(data.indices),
        };
        u32 offsets[GEOMETRY_STREAM_COUNT]{};
        u32 size = 0;
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            offsets[i] = size;
            size += mesh.lods[lod].ranges[i].block_count * BLOCK_SIZE;
        }

        void* const storage = m_allocator.try_allocate(
            sizeof(GeometryUpload) + size,
            alignof(GeometryUpload),
            WG_ALLOC_META("render mesh upload")
        );
        if (storage == nullptr) {
            return StatusCode::OutOfMemory;
        }

        auto* const upload = std::construct_at(static_cast<GeometryUpload*>(storage));
        upload->mesh       = handle;
        upload->lod        = lod;
        upload->data       = reinterpret_cast<byte*>(upload + 1);
        std::memset(upload->data, 0, size);
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            upload->offsets[i] = offsets[i];
            std::memcpy(upload->data + offsets[i], sources[i].data(), sources[i].size());
        }

        (m_last_upload != nullptr ? m_last_upload->next : m_first_upload) = upload;
        m_last_upload                                                     = upload;
        m_waiting_bytes += size;
        return StatusCode::Ok;
    }

    void Geometry::destroy_mesh(Handle<Mesh> handle) noexcept {
        MeshRecord& mesh = m_meshes.get(handle);
        WG_VERIFY(mesh.instance_count == 0, "Remove all instances of a mesh first");
        discard_uploads(handle);
        for (u32 i = 0; i < mesh.lod_count; ++i) {
            release_lod(mesh.lods[i]);
        }

        m_allocator.deallocate(mesh.submeshes);
        m_meshes.destroy(handle);
    }

    void Geometry::release_lod(const MeshLod& lod) noexcept {
        RetiredLod retired{.ranges = {}, .frame = m_frame};
        std::ranges::copy(lod.ranges, retired.ranges);
        if (m_retired.try_push_back(retired) == nullptr) {
            // Uploads of later frames wait for earlier reads, so a full list is still safe.
            free_ranges(retired.ranges);
        }
    }

    void Geometry::free_ranges(const GeometryRange* ranges) noexcept {
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            if (ranges[i].block_count > 0) {
                m_ranges[i].free(ranges[i].first_block, ranges[i].block_count);
            }
        }
    }

    void Geometry::discard_uploads(Handle<Mesh> mesh) noexcept {
        GeometryUpload* previous = nullptr;
        for (GeometryUpload* upload = m_first_upload; upload != nullptr;) {
            GeometryUpload* const next = upload->next;
            if (upload->mesh == mesh) {
                for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
                    const u32 blocks = m_meshes.get(mesh).lods[upload->lod].ranges[i].block_count;
                    m_waiting_bytes -= u64{blocks - upload->copied[i]} * BLOCK_SIZE;
                }

                (previous != nullptr ? previous->next : m_first_upload) = next;
                m_allocator.deallocate(upload);
            } else {
                previous = upload;
            }

            upload = next;
        }

        m_last_upload = previous;
    }

    void Geometry::release_retired(u32 frame) noexcept {
        m_frame     = frame;
        usize count = 0;
        while (count < m_retired.size() && frame - m_retired[count].frame >= RETIRED_FRAMES) {
            free_ranges(m_retired[count++].ranges);
        }

        std::move(m_retired.begin() + count, m_retired.end(), m_retired.begin());
        m_retired.resize(m_retired.size() - count);
    }

    u64 Geometry::update(rdg::RenderGraph& graph, const UploadPipelines& pipelines, u64 budget, u32 frame) noexcept {
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            m_buffers[i].import(graph, BUFFER_NAMES[i]);
        }

        release_retired(frame);
        if (m_first_upload == nullptr) {
            return budget;
        }

        // Decide first how many blocks fit, because each stream needs one piece of frame memory.
        u64 counts[GEOMETRY_STREAM_COUNT]{};
        u64 available = budget / BLOCK_SIZE;
        for (const GeometryUpload* upload = m_first_upload; upload != nullptr && available > 0; upload = upload->next) {
            const MeshLod& lod = m_meshes.get(upload->mesh).lods[upload->lod];
            for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
                const u64 blocks = std::min<u64>(lod.ranges[i].block_count - upload->copied[i], available);
                counts[i] += blocks;
                available -= blocks;
            }
        }

        RecordUpload records[GEOMETRY_STREAM_COUNT];
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            if (counts[i] > 0 && !records[i].initialize(m_device, static_cast<u32>(counts[i]), BLOCK_SIZE)) {
                return 0; // The frame memory is full. Try again in the next frame.
            }
        }

        while (m_first_upload != nullptr) {
            GeometryUpload& upload      = *m_first_upload;
            MeshRecord&     mesh        = m_meshes.get(upload.mesh);
            bool            is_finished = true;
            for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
                const GeometryRange& range = mesh.lods[upload.lod].ranges[i];
                while (upload.copied[i] < range.block_count && records[i].get_count() < counts[i]) {
                    const u32        block  = upload.copied[i]++;
                    const Span<byte> target = records[i].add(range.first_block + block);
                    std::memcpy(target.data(), upload.data + upload.offsets[i] + usize{block} * BLOCK_SIZE, BLOCK_SIZE);
                    m_waiting_bytes -= BLOCK_SIZE;
                }

                is_finished = is_finished && upload.copied[i] == range.block_count;
            }

            if (!is_finished) {
                break;
            }

            mesh.first_loaded_lod = std::min(mesh.first_loaded_lod, upload.lod);
            m_first_upload        = upload.next;
            m_allocator.deallocate(&upload);
        }

        if (m_first_upload == nullptr) {
            m_last_upload = nullptr;
        }

        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            records[i]
                .add_copy_pass(graph, "upload geometry", pipelines, {.buffer = m_buffers[i], .stride = BLOCK_SIZE});
        }

        return available * BLOCK_SIZE;
    }

    u64 Geometry::get_used_memory() const noexcept {
        u64 blocks = 0;
        for (const RangeAllocator& ranges : m_ranges) {
            blocks += ranges.get_used();
        }

        return blocks * BLOCK_SIZE;
    }

} // namespace wmoge::render::detail
