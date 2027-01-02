// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "light_probes_internal.hpp"

#include "../log_internal.hpp"

#include <wmoge/core/try.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        constexpr u32 BYTES_PER_PROBE = 24; ///< Four half floats for each color.

        [[nodiscard]] LightProbesData to_data(const asset::LoadContext& load) noexcept {
            const auto& desc = load.get_description<LightProbesDesc>();
            return {
                .counts = {desc.counts[0], desc.counts[1], desc.counts[2]},
                .groups = desc.groups.view(),
                .values = load.part,
            };
        }

    } // namespace

    u64 get_light_probes_size(const Vec3u& counts, Span<const u8> groups) noexcept {
        constexpr u32 MAX_COUNT = 1u << 20;
        if (counts.x == 0 || counts.y == 0 || counts.z == 0 || counts.x > MAX_COUNT || counts.y > MAX_COUNT
            || counts.z > MAX_COUNT || groups.empty() || groups.size() > LightGroups::COUNT
            || std::ranges::adjacent_find(groups, std::greater_equal<>()) != groups.end()
            || groups.back() >= LightGroups::COUNT) {
            return 0;
        }

        const u64 count = u64{counts.x} * counts.y * counts.z;
        return count <= MAX_COUNT ? count * groups.size() * BYTES_PER_PROBE : 0;
    }

    Status LightProbeAssets::initialize(const RendererSettings& settings) noexcept {
        const u32 count = settings.max_probe_volumes;
        WG_TRY(m_probes.try_reserve(count, WG_ALLOC_META("light probes")));

        // Uploads of assets that are already gone can still run.
        WG_TRY(m_uploads.try_reserve(usize{count} * 2, WG_ALLOC_META("light probes")));
        WG_TRY(m_completions.initialize({.allocator = m_allocator, .capacity = count * 2}));
        m_is_available = true;
        return StatusCode::Ok;
    }

    void LightProbeAssets::shutdown() noexcept {
        if (!m_is_available) {
            return;
        }

        m_is_available = false;
        m_probes.for_each([&](Handle<LightProbes>, LightProbesRecord& record) {
            if (record.block) {
                m_uploader.cancel(record.block);
            }

            if (record.buffer) {
                m_device.destroy(record.buffer);
            }
        });
        m_uploader.cancel_all(m_completions);
        m_completions.drain([](const rhi::Completion&) {});
        m_uploads.for_each([&](Handle<ProbeUpload>, ProbeUpload& upload) { m_device.destroy(upload.buffer); });
        m_uploads.release();
        m_probes.release();
    }

    Result<Handle<LightProbes>> LightProbeAssets::create(const LightProbesData& data) noexcept {
        if (data.values.empty() || get_light_probes_size(data.counts, data.groups) != data.values.size()) {
            return StatusCode::InvalidArgument;
        }

        const Handle<LightProbes> probes = reserve();
        if (!probes) {
            return StatusCode::OutOfCapacity;
        }

        // The data is not available later, so the upload has to start at once.
        prepare(probes, data.values);
        const Status status = m_probes.get(probes).block ? load(probes, data).status() : StatusCode::OutOfCapacity;
        if (!status) {
            destroy(probes);
            return status;
        }

        return probes;
    }

    void LightProbeAssets::destroy(Handle<LightProbes> probes) noexcept {
        clear(probes);
        free(probes);
    }

    Handle<LightProbes> LightProbeAssets::reserve() noexcept {
        const Handle<LightProbes> probes = m_probes.try_emplace();
        if (!probes) {
            WG_LOG_ERROR(LOG_RENDER, "Too many baked volumes. Raise render.max_probe_volumes");
        }

        return probes;
    }

    void LightProbeAssets::prepare(Handle<LightProbes> probes, Span<const byte> values) noexcept {
        const auto block = m_uploader.reserve(values.size());
        if (block) {
            std::memcpy(block.value().data.data(), values.data(), values.size());
            m_probes.get(probes).block = block.value().handle;
        }
    }

    Result<bool> LightProbeAssets::load(Handle<LightProbes> probes, const LightProbesData& data) noexcept {
        LightProbesRecord& record = m_probes.get(probes);
        if (record.buffer) {
            return true;
        }

        if (record.upload) {
            return m_uploads.get(record.upload).stage == ProbeUpload::Stage::Failed
                       ? Result<bool>(StatusCode::DeviceLost)
                       : Result<bool>(false);
        }

        if (!record.block) {
            prepare(probes, data.values);
            if (!record.block) {
                return false; // No staging memory right now.
            }
        }

        if (m_uploads.full()) {
            return false;
        }

        const auto buffer = m_device.create_buffer({
            .name  = "light probes",
            .size  = data.values.size(),
            .usage = rhi::BufferUsage::ShaderRead | rhi::BufferUsage::CopyDestination,
        });
        WG_TRY(buffer.status());
        record.counts = data.counts;
        record.groups.clear();
        for (const u8 group : data.groups) {
            record.groups.push_back(group);
        }

        const Handle<ProbeUpload> upload = m_uploads.emplace(ProbeUpload{.owner = probes, .buffer = buffer.value()});
        const Status              status = m_uploader.submit({
            .block        = record.block,
            .destination  = buffer.value(),
            .size         = data.values.size(),
            .final_state  = rhi::ResourceState::ShaderRead,
            .final_stages = rhi::ShaderStage::Compute,
            .queue        = &m_completions,
            .user_data    = upload.hash(),
        });
        if (!status) {
            m_device.destroy(buffer.value());
            m_uploads.destroy(upload);
            return status == StatusCode::OutOfCapacity ? Result<bool>(false) : Result<bool>(status);
        }

        record.block  = {};
        record.upload = upload;
        return false;
    }

    void LightProbeAssets::clear(Handle<LightProbes> probes) noexcept {
        LightProbesRecord& record = m_probes.get(probes);
        if (record.block) {
            m_uploader.cancel(record.block);
        }

        if (record.upload) {
            // The uploader needs the buffer until it reports the end.
            ProbeUpload& upload = m_uploads.get(record.upload);
            if (upload.stage == ProbeUpload::Stage::Running) {
                upload.owner = {};
            } else {
                m_device.destroy(upload.buffer);
                m_uploads.destroy(record.upload);
            }
        }

        if (record.buffer) {
            m_device.destroy(record.buffer);
        }

        record = {};
    }

    LightProbesRecord* LightProbeAssets::find_loaded(Handle<LightProbes> probes) noexcept {
        LightProbesRecord* const record = m_probes.find(probes);
        return record != nullptr && record->buffer ? record : nullptr;
    }

    u64 LightProbeAssets::get_memory_size(Handle<LightProbes> probes) const noexcept {
        const LightProbesRecord& record = m_probes.get(probes);
        return record.buffer || record.upload ? get_light_probes_size(record.counts, record.groups.as_span()) : 0;
    }

    void LightProbeAssets::update() noexcept {
        rhi::Completion completions[16];
        usize           count = 0;
        while ((count = m_completions.poll(completions)) > 0) {
            for (usize i = 0; i < count; ++i) {
                const auto   handle = asset::to_handle<ProbeUpload>({completions[i].user_data});
                ProbeUpload& upload = m_uploads.get(handle);
                if (!upload.owner) {
                    m_device.destroy(upload.buffer);
                    m_uploads.destroy(handle);
                } else if (!completions[i].status) {
                    upload.stage = ProbeUpload::Stage::Failed;
                } else {
                    LightProbesRecord& record = m_probes.get(upload.owner);
                    record.buffer             = upload.buffer;
                    record.upload             = {};
                    m_uploads.destroy(handle);
                }
            }
        }
    }

    asset::RawHandle LightProbesLoader::reserve(asset::AssetIndex) noexcept {
        return asset::to_raw_handle(m_assets.reserve());
    }

    Status LightProbesLoader::prepare(const asset::LoadContext& load) noexcept {
        const LightProbesData data = to_data(load);
        if (data.values.empty() || get_light_probes_size(data.counts, data.groups) != data.values.size()) {
            return StatusCode::CorruptData;
        }

        m_assets.prepare(asset::to_handle<LightProbes>(load.handle), load.part);
        return StatusCode::Ok;
    }

    Result<asset::LoadStep> LightProbesLoader::finish(const asset::LoadContext& load) noexcept {
        const auto is_done = m_assets.load(asset::to_handle<LightProbes>(load.handle), to_data(load));
        WG_TRY(is_done.status());
        return is_done.value() ? asset::LoadStep::Done : asset::LoadStep::Pending;
    }

    u64 LightProbesLoader::get_memory_size(asset::RawHandle handle) const noexcept {
        return m_assets.get_memory_size(asset::to_handle<LightProbes>(handle));
    }

    void LightProbesLoader::trim(asset::RawHandle, u32) noexcept {}

    void LightProbesLoader::unload(asset::RawHandle handle) noexcept {
        m_assets.clear(asset::to_handle<LightProbes>(handle));
    }

    void LightProbesLoader::free_slot(asset::RawHandle handle) noexcept {
        m_assets.free(asset::to_handle<LightProbes>(handle));
    }

} // namespace wmoge::render::detail
