// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "../scene/handle_table_internal.hpp"
#include "geometry_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/culling.generated.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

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

    GeometryLayout get_geometry_layout(VertexFormat format, u32 vertex_count, u32 index_count) noexcept {
        constexpr u64 BLOCK_SIZE  = GeometryLayout::BLOCK_SIZE;
        constexpr u64 VERTEX_UNIT = 16; // The positions of so many vertices fill whole blocks.

        const u64 units                         = (vertex_count + VERTEX_UNIT - 1) / VERTEX_UNIT;
        const u64 blocks[GEOMETRY_STREAM_COUNT] = {
            units * VERTEX_UNIT * sizeof(Vec3) / BLOCK_SIZE,
            (u64{vertex_count} * get_attribute_size(format) + BLOCK_SIZE - 1) / BLOCK_SIZE,
            (u64{index_count} * sizeof(u32) + BLOCK_SIZE - 1) / BLOCK_SIZE,
        };
        if ((blocks[0] + blocks[1] + blocks[2]) * BLOCK_SIZE > 0xFFFF'FFFFu) {
            return {};
        }

        GeometryLayout layout;
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            layout.offsets[i] = layout.size;
            layout.blocks[i]  = static_cast<u32>(blocks[i]);
            layout.size += static_cast<u32>(blocks[i] * BLOCK_SIZE);
        }

        return layout;
    }

} // namespace wmoge::render

namespace wmoge::render::detail {

    namespace {

        using shaders::culling::MeshEntry;

        constexpr u32 BLOCK_SIZE     = GeometryLayout::BLOCK_SIZE;
        constexpr u32 RETIRED_FRAMES = 4; ///< More than any device keeps in flight.

        constexpr StringView BUFFER_NAMES[GEOMETRY_STREAM_COUNT] = {"positions", "attributes", "indices"};

        /** @brief Parts of the geometry memory, chosen for 16 bytes of attributes and about five indices per vertex. */
        constexpr u64 STREAM_SHARES[GEOMETRY_STREAM_COUNT] = {25, 35, 40};

        /** @brief Check everything that would otherwise read outside of the data. */
        [[nodiscard]] bool is_valid_desc(const GeometryDesc& desc) noexcept {
            const bool is_supported =
                desc.format == VertexFormat::Static || desc.format == VertexFormat::StaticColorUv2;
            if (!is_supported || desc.lods.empty() || desc.lods.size() > MeshData::MAX_LODS || desc.slot_count == 0
                || desc.slot_count > MeshData::MAX_SLOTS || desc.bounds.is_empty()) {
                return false;
            }

            usize submesh_count = 0;
            for (const GeometryDesc::Lod& lod : desc.lods) {
                submesh_count += lod.submeshes.size();
                if (lod.vertex_count == 0 || lod.index_count == 0 || lod.submeshes.empty()
                    || get_geometry_layout(desc.format, lod.vertex_count, lod.index_count).size == 0) {
                    return false;
                }

                for (const SubmeshData& submesh : lod.submeshes) {
                    if (submesh.slot >= desc.slot_count || submesh.index_count == 0 || submesh.index_count % 3 != 0
                        || submesh.first_index > lod.index_count
                        || submesh.index_count > lod.index_count - submesh.first_index) {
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
          m_retired(allocator),
          m_changed(allocator) {}

    Status Geometry::initialize(const RendererSettings& settings) noexcept {
        WG_TRY(m_meshes.try_reserve(settings.max_meshes, WG_ALLOC_META("render meshes")));
        WG_TRY(m_retired.try_reserve(settings.max_meshes, WG_ALLOC_META("render meshes")));

        WG_TRY(m_changed.try_reserve(settings.max_meshes, WG_ALLOC_META("render meshes")));
        WG_TRY(m_mesh_buffer.create(m_device, "meshes", u64{settings.max_meshes} * sizeof(MeshEntry)));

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

        m_mesh_buffer.destroy(m_device);
    }

    Result<Handle<Mesh>> Geometry::create_mesh(const MeshData& data) noexcept {
        GeometryDesc::Lod lods[MeshData::MAX_LODS];
        if (data.lods.size() > MeshData::MAX_LODS) {
            return StatusCode::InvalidArgument;
        }

        for (usize i = 0; i < data.lods.size(); ++i) {
            const MeshLodData& lod = data.lods[i];
            lods[i]                = {
                .screen_size  = lod.screen_size,
                .vertex_count = static_cast<u32>(lod.positions.size()),
                .index_count  = static_cast<u32>(lod.indices.size()),
                .submeshes    = lod.submeshes,
            };
            if (lod.attributes.size() != lod.positions.size() * get_attribute_size(data.format)
                || std::ranges::any_of(lod.indices, [&](u32 index) { return index >= lod.positions.size(); })) {
                return StatusCode::InvalidArgument;
            }
        }

        const Handle<Mesh> handle = reserve_mesh();
        if (!handle) {
            return StatusCode::OutOfCapacity;
        }

        Status status = open_mesh(
            handle,
            {
                .format     = data.format,
                .bounds     = data.bounds,
                .slot_count = data.slot_count,
                .lods       = Span<const GeometryDesc::Lod>(lods).first(data.lods.size()),
            }
        );

        // The coarsest LOD comes first, so the mesh appears early.
        for (usize i = data.lods.size(); i-- > 0 && status;) {
            const MeshLodData&     source                         = data.lods[i];
            const Span<const byte> streams[GEOMETRY_STREAM_COUNT] = {
                std::as_bytes(source.positions),
                source.attributes,
                std::as_bytes(source.indices),
            };
            const GeometryLayout layout = get_geometry_layout(data.format, lods[i].vertex_count, lods[i].index_count);
            GeometryUpload*      upload = nullptr;
            status = enqueue_lod(handle, static_cast<u32>(i), layout, nullptr, upload, layout.size);
            if (status) {
                auto* const target = reinterpret_cast<byte*>(upload + 1);
                std::memset(target, 0, layout.size);
                for (usize stream = 0; stream < GEOMETRY_STREAM_COUNT; ++stream) {
                    std::memcpy(target + layout.offsets[stream], streams[stream].data(), streams[stream].size());
                }

                upload->data = target;
            }
        }

        if (!status) {
            if (status == StatusCode::OutOfCapacity) {
                WG_LOG_ERROR(LOG_RENDER, "No memory for a mesh. Raise render.geometry_memory_mb");
            }

            destroy_mesh(handle);
            return status;
        }

        return handle;
    }

    void Geometry::destroy_mesh(Handle<Mesh> mesh) noexcept {
        close_mesh(mesh);
        free_mesh(mesh);
    }

    Handle<Mesh> Geometry::reserve_mesh() noexcept {
        const Handle<Mesh> handle = m_meshes.try_emplace();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many meshes. Raise render.max_meshes");
        }

        return handle;
    }

    void Geometry::free_mesh(Handle<Mesh> mesh) noexcept {
        // Another mesh can take the same entry, which must occur only once in the list.
        if (m_meshes.get(mesh).is_changed) {
            *std::ranges::find(m_changed, mesh) = m_changed.back();
            m_changed.pop_back();
        }

        m_meshes.destroy(mesh);
    }

    Status Geometry::open_mesh(Handle<Mesh> handle, const GeometryDesc& desc) noexcept {
        if (!is_valid_desc(desc)) {
            return StatusCode::InvalidArgument;
        }

        u32 submesh_count = 0;
        for (const GeometryDesc::Lod& lod : desc.lods) {
            submesh_count += static_cast<u32>(lod.submeshes.size());
        }

        auto* const submeshes =
            try_allocate_storage<SubmeshData>(m_allocator, submesh_count, WG_ALLOC_META("render meshes"));
        if (submeshes == nullptr) {
            return StatusCode::OutOfMemory;
        }

        MeshRecord& mesh      = m_meshes.get(handle);
        mesh.format           = desc.format;
        mesh.sphere.center    = (desc.bounds.min + desc.bounds.max) * 0.5f;
        mesh.sphere.radius    = math::length(desc.bounds.max - mesh.sphere.center);
        mesh.slot_count       = desc.slot_count;
        mesh.lod_count        = static_cast<u32>(desc.lods.size());
        mesh.submesh_count    = submesh_count;
        mesh.first_loaded_lod = mesh.lod_count;
        mesh.submeshes        = submeshes;

        u32 first = 0;
        for (u32 i = 0; i < mesh.lod_count; ++i) {
            const GeometryDesc::Lod& source = desc.lods[i];
            mesh.lods[i]                    = {
                .screen_size   = source.screen_size,
                .first_submesh = first,
                .submesh_count = static_cast<u32>(source.submeshes.size()),
                .vertex_count  = source.vertex_count,
                .index_count   = source.index_count,
            };
            std::uninitialized_copy(source.submeshes.begin(), source.submeshes.end(), submeshes + first);
            first += mesh.lods[i].submesh_count;
        }

        mark_changed(handle);
        return StatusCode::Ok;
    }

    void Geometry::close_mesh(Handle<Mesh> handle) noexcept {
        MeshRecord& mesh = m_meshes.get(handle);
        WG_VERIFY(mesh.instance_count == 0, "Remove all instances of a mesh first");
        trim_lods(handle, mesh.lod_count);
        m_allocator.deallocate(mesh.submeshes);

        const asset::AssetIndex asset      = mesh.asset;
        const bool              is_changed = mesh.is_changed;
        mesh                               = {};
        mesh.asset                         = asset;
        mesh.is_changed                    = is_changed;
        mark_changed(handle);
    }

    Status Geometry::load_lod(Handle<Mesh> handle, u32 lod, Span<const byte> data) noexcept {
        const MeshRecord&    mesh = m_meshes.get(handle);
        const GeometryLayout layout =
            get_geometry_layout(mesh.format, mesh.lods[lod].vertex_count, mesh.lods[lod].index_count);
        if (data.size() != layout.size) {
            return StatusCode::CorruptData;
        }

        GeometryUpload* upload = nullptr;
        return enqueue_lod(handle, lod, layout, data.data(), upload);
    }

    void Geometry::trim_lods(Handle<Mesh> handle, u32 first_lod) noexcept {
        MeshRecord& mesh = m_meshes.get(handle);
        discard_uploads(handle, first_lod);
        mesh.first_loaded_lod = std::max(mesh.first_loaded_lod, first_lod);
        for (u32 i = 0; i < first_lod; ++i) {
            release_lod(mesh.lods[i]);
        }

        mark_changed(handle);
    }

    void Geometry::mark_changed(Handle<Mesh> handle) noexcept {
        MeshRecord& mesh = m_meshes.get(handle);
        if (!mesh.is_changed) {
            mesh.is_changed = true;
            m_changed.push_back(handle);
        }
    }

    Status Geometry::allocate_lod(const GeometryLayout& layout, LodRecord& lod) noexcept {
        GeometryRange ranges[GEOMETRY_STREAM_COUNT];
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            const u32 first_block = m_ranges[i].allocate(layout.blocks[i]);
            if (first_block == RangeAllocator::NO_RANGE) {
                free_ranges(ranges);
                return StatusCode::OutOfCapacity;
            }

            ranges[i] = {.first_block = first_block, .block_count = layout.blocks[i]};
        }

        std::ranges::copy(ranges, lod.ranges);
        lod.first_vertex    = static_cast<u32>(u64{ranges[0].first_block} * BLOCK_SIZE / sizeof(Vec3));
        lod.first_attribute = ranges[1].first_block * BLOCK_SIZE;
        lod.first_index     = ranges[2].first_block * (BLOCK_SIZE / sizeof(u32));
        return StatusCode::Ok;
    }

    /** @brief Add an upload of a LOD, with room for a copy of the data behind it if needed. */
    Status Geometry::enqueue_lod(
        Handle<Mesh>          handle,
        u32                   lod,
        const GeometryLayout& layout,
        const byte*           data,
        GeometryUpload*&      out_upload,
        usize                 extra_size
    ) noexcept {
        LodRecord& record = m_meshes.get(handle).lods[lod];
        WG_VERIFY(!record.has_memory());
        void* const storage = m_allocator.try_allocate(
            sizeof(GeometryUpload) + extra_size,
            alignof(GeometryUpload),
            WG_ALLOC_META("render mesh upload")
        );
        if (storage == nullptr) {
            return StatusCode::OutOfMemory;
        }

        if (const Status status = allocate_lod(layout, record); !status) {
            m_allocator.deallocate(storage);
            return status;
        }

        out_upload       = std::construct_at(static_cast<GeometryUpload*>(storage));
        out_upload->mesh = handle;
        out_upload->lod  = lod;
        out_upload->data = data;
        std::ranges::copy(layout.offsets, out_upload->offsets);
        (m_last_upload != nullptr ? m_last_upload->next : m_first_upload) = out_upload;
        m_last_upload                                                     = out_upload;
        m_waiting_bytes += layout.size;
        return StatusCode::Ok;
    }

    void Geometry::release_lod(LodRecord& lod) noexcept {
        if (!lod.has_memory()) {
            return;
        }

        RetiredLod retired{.ranges = {}, .frame = m_frame};
        std::ranges::copy(lod.ranges, retired.ranges);
        std::ranges::fill(lod.ranges, GeometryRange{});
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

    void Geometry::discard_uploads(Handle<Mesh> mesh, u32 end_lod) noexcept {
        GeometryUpload* previous = nullptr;
        for (GeometryUpload* upload = m_first_upload; upload != nullptr;) {
            GeometryUpload* const next = upload->next;
            if (upload->mesh == mesh && upload->lod < end_lod) {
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

        m_mesh_buffer.import(graph, "meshes");
        release_retired(frame);
        if (m_first_upload != nullptr) {
            upload_data(graph, pipelines, budget);
        }

        upload_table(graph, pipelines);
        return budget;
    }

    void Geometry::upload_data(rdg::RenderGraph& graph, const UploadPipelines& pipelines, u64& budget) noexcept {
        // Decide first how many blocks fit, because each stream needs one piece of frame memory.
        u64 counts[GEOMETRY_STREAM_COUNT]{};
        u64 available = budget / BLOCK_SIZE;
        for (const GeometryUpload* upload = m_first_upload; upload != nullptr && available > 0; upload = upload->next) {
            const LodRecord& lod = m_meshes.get(upload->mesh).lods[upload->lod];
            for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
                const u64 blocks = std::min<u64>(lod.ranges[i].block_count - upload->copied[i], available);
                counts[i] += blocks;
                available -= blocks;
            }
        }

        RecordUpload records[GEOMETRY_STREAM_COUNT];
        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            if (counts[i] > 0 && !records[i].initialize(m_device, static_cast<u32>(counts[i]), BLOCK_SIZE)) {
                budget = 0; // The frame memory is full. Try again in the next frame.
                return;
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
            mark_changed(upload.mesh);
            m_first_upload = upload.next;
            m_allocator.deallocate(&upload);
        }

        if (m_first_upload == nullptr) {
            m_last_upload = nullptr;
        }

        for (usize i = 0; i < GEOMETRY_STREAM_COUNT; ++i) {
            records[i]
                .add_copy_pass(graph, "upload geometry", pipelines, {.buffer = m_buffers[i], .stride = BLOCK_SIZE});
        }

        budget = available * BLOCK_SIZE;
    }

    void Geometry::upload_table(rdg::RenderGraph& graph, const UploadPipelines& pipelines) noexcept {
        RecordUpload records;
        if (m_changed.empty() || !records.initialize(m_device, static_cast<u32>(m_changed.size()), sizeof(MeshEntry))) {
            return;
        }

        for (const Handle<Mesh> handle : m_changed) {
            MeshRecord& mesh = m_meshes.get(handle);
            mesh.is_changed  = false;
            MeshEntry entry{
                .center           = mesh.sphere.center,
                .radius           = mesh.sphere.radius,
                .lod_count        = mesh.lod_count,
                .first_loaded_lod = mesh.first_loaded_lod,
            };
            for (u32 i = 0; i < mesh.lod_count; ++i) {
                const LodRecord& lod      = mesh.lods[i];
                entry.screen_sizes[i]     = lod.screen_size;
                entry.submeshes[i]        = lod.first_submesh | (lod.submesh_count << 16);
                entry.first_vertices[i]   = lod.first_vertex;
                entry.first_attributes[i] = lod.first_attribute;
                entry.first_indices[i]    = lod.first_index;
            }

            records.add(get_index(handle), entry);
        }

        m_changed.clear();
        records.add_copy_pass(
            graph,
            "upload mesh table",
            pipelines,
            {.buffer = m_mesh_buffer, .stride = sizeof(MeshEntry)}
        );
    }

    u64 Geometry::get_used_memory() const noexcept {
        u64 blocks = 0;
        for (const RangeAllocator& ranges : m_ranges) {
            blocks += ranges.get_used();
        }

        return blocks * BLOCK_SIZE;
    }

} // namespace wmoge::render::detail
