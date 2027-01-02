// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_system.hpp>

#include "asset_store_internal.hpp"

#include <wmoge/core/format.hpp>

#include <memory>

namespace wmoge::asset {

    AssetSystem::AssetSystem(
        io::AsyncIo&                async_io,
        io::FileSystem&             files,
        jobs::JobSystem&            jobs,
        const schema::TypeRegistry& types,
        const LoaderRegistry&       loaders,
        MemoryDomainId              memory_domain
    ) noexcept
        : m_async_io(async_io),
          m_files(files),
          m_jobs(jobs),
          m_types(types),
          m_loaders(loaders),
          m_allocator(memory_domain) {}

    Status AssetSystem::initialize(const AssetSystemDesc& desc) noexcept {
        WG_VERIFY(!m_store);
        auto* memory = try_allocate_storage<detail::AssetStore>(m_allocator, 1, WG_ALLOC_META("asset store"));
        if (!memory) {
            return StatusCode::OutOfMemory;
        }

        m_store = std::construct_at(memory, *this, m_async_io, m_files, m_jobs, m_types, m_loaders, m_allocator);
        const Status status = m_store->initialize(desc);
        if (!status) {
            shutdown();
        }

        return status;
    }

    void AssetSystem::shutdown() noexcept {
        if (m_store) {
            std::destroy_at(m_store);
            m_allocator.deallocate(m_store);
            m_store = nullptr;
        }
    }

    void AssetSystem::update() noexcept {
        m_store->update();
    }

    void AssetSystem::set_wanted_level(AssetIndex asset, u32 level, Priority priority) noexcept {
        m_store->set_wanted_level(detail::to_index(asset), level, priority);
    }

    AssetIndex AssetSystem::find(AssetId id) const noexcept {
        return m_store->get_graph().find(id.uuid());
    }

    AssetIndex AssetSystem::find(StringId name) const noexcept {
        return m_store->get_graph().find(name);
    }

    bool AssetSystem::unload_unused() noexcept {
        return m_store->unload_unused();
    }

    u32 AssetSystem::get_asset_count() const noexcept {
        return m_store->get_graph().get_asset_count();
    }

    StringId AssetSystem::get_type(AssetIndex asset) const noexcept {
        return m_store->get_graph().get_asset(detail::to_index(asset)).type;
    }

    AssetId AssetSystem::get_id(AssetIndex asset) const noexcept {
        return m_store->get_graph().get_id(detail::to_index(asset));
    }

    AssetState AssetSystem::get_state(AssetIndex asset) const noexcept {
        return m_store->get_record(asset).state;
    }

    u32 AssetSystem::get_loaded_level(AssetIndex asset) const noexcept {
        return m_store->get_record(asset).loaded_level;
    }

    u32 AssetSystem::get_level_count(AssetIndex asset) const noexcept {
        return m_store->get_level_count(detail::to_index(asset));
    }

    StringView AssetSystem::format_failure(AssetIndex asset, Span<char> buffer) const noexcept {
        const auto get_cause = [&](u32 index) {
            return m_store->get_record(static_cast<AssetIndex>(index)).failed_dependency;
        };
        const detail::AssetRecord& record = m_store->get_record(asset);
        if (record.state != AssetState::Failed) {
            return {};
        }

        const u32 target = detail::to_index(asset);
        u32       cause  = target;
        while (get_cause(cause) != detail::NO_ASSET) {
            cause = get_cause(cause);
        }

        usize      size = 0;
        const auto id   = [&](u32 index) { return m_store->get_graph().get_id(index).uuid(); };
        const auto text = try_format_to(buffer, "Asset {} failed: {}", id(cause), record.failure);
        if (!text) {
            return {};
        }

        size = text.value().size();
        while (cause != target) {
            // The links lead from the asset to the cause, so search for the one before.
            u32 dependent = target;
            while (get_cause(dependent) != cause) {
                dependent = get_cause(dependent);
            }

            const auto step = try_format_to(buffer.subspan(size), ", needed by {}", id(dependent));
            if (!step) {
                break;
            }

            size += step.value().size();
            cause = dependent;
        }

        return {buffer.data(), size};
    }

    AssetStats AssetSystem::get_stats() const noexcept {
        return m_store->get_stats();
    }

    AssetIndex AssetSystem::find(StringId type, RawHandle handle) const noexcept {
        return m_store->find({type, handle.bits});
    }

    RawHandle AssetSystem::get_handle(AssetIndex asset, StringId type) const noexcept {
        if (asset == AssetIndex::Invalid || m_store->get_graph().get_asset(detail::to_index(asset)).type != type) {
            return {};
        }

        return m_store->get_record(asset).handle;
    }

    const void* AssetSystem::get_data(StringId type, RawHandle handle) const noexcept {
        return m_store->get_data(type, handle);
    }

} // namespace wmoge::asset
