// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "asset_store_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/asset/asset_source.hpp>
#include <wmoge/asset/package_format.hpp>
#include <wmoge/compression/compression.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/platform/clock.hpp>

#include <algorithm>
#include <bit>
#include <cstring>

namespace wmoge::asset::detail {

    namespace {

        constexpr usize ALIGNMENT = StagingArena::ALIGNMENT;

        [[nodiscard]] constexpr usize align_size(usize size) noexcept {
            return (size + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
        }

        [[nodiscard]] constexpr u32 to_list(ListId list, Priority priority = Priority::High) noexcept {
            return static_cast<u32>(list) + static_cast<u32>(priority);
        }

        [[nodiscard]] usize get_stored_size(Span<const ManifestBlock> blocks) noexcept {
            usize size = 0;
            for (const ManifestBlock& block : blocks) {
                size += block.stored_size;
            }

            return size;
        }

        /** @brief Check one stored block and unpack it to its place in the piece. */
        [[nodiscard]] Status unpack_block(const PieceLoad& piece, u32 index) noexcept {
            const ManifestBlock&   block  = piece.blocks[index];
            const auto             offset = static_cast<usize>(block.offset - piece.blocks.front().offset);
            const Span<const byte> stored = piece.stored.subspan(offset, block.stored_size);
            if (compute_checksum(stored) != block.checksum) {
                return StatusCode::CorruptData;
            }

            return compression::decompress(
                static_cast<compression::Codec>(block.codec),
                stored,
                piece.unpacked.subspan(usize{index} * PACKAGE_BLOCK_SIZE, block.original_size)
            );
        }

    } // namespace

    AssetStore::AssetStore(
        AssetSystem&                owner,
        io::AsyncIo&                async_io,
        io::FileSystem&             files,
        jobs::JobSystem&            jobs,
        const schema::TypeRegistry& types,
        const LoaderRegistry&       loaders,
        Allocator&                  allocator
    ) noexcept
        : m_owner(owner),
          m_async_io(async_io),
          m_files(files),
          m_jobs(jobs),
          m_types(types),
          m_loaders(loaders),
          m_allocator(allocator),
          m_graph(allocator),
          m_data_loader(allocator),
          m_staging(allocator),
          m_records(allocator),
          m_stack(allocator),
          m_loads(allocator),
          m_active(allocator),
          m_group_entries(allocator),
          m_assets_by_handle(allocator) {}

    AssetStore::~AssetStore() {
        WG_VERIFY(m_group_entries.empty(), "Asset groups must be released before the asset system shuts down");
        for (const Handle<AssetLoad> load : m_active) {
            cancel_load(m_loads.get(load));
        }

        m_requests.drain([this](const io::Completion& completion) { accept(completion); });
        m_tasks.drain([this](const jobs::Completion& completion) { accept(completion); });
        while (!m_active.empty()) {
            end_load(m_active.size() - 1);
        }

        while (m_lists[to_list(ListId::Released)].count) {
            unload(m_lists[to_list(ListId::Released)].first);
        }
    }

    Status AssetStore::initialize(const AssetSystemDesc& desc) noexcept {
        if (!desc.source || !desc.max_loads || !desc.max_group_entries) {
            return StatusCode::InvalidArgument;
        }

        m_source        = desc.source;
        m_memory_budget = desc.memory_budget;
        m_update_budget = desc.update_budget;
        WG_TRY(m_graph.initialize(m_source->get_manifest()));

        // Every walk pushes each edge or asset at most once, and at most two of them nest.
        const usize asset_count = m_graph.get_asset_count();
        const usize stack_size  = 2 * (m_graph.get_dependency_count() + asset_count + 1);
        WG_TRY(m_stack.try_reserve(stack_size, WG_ALLOC_META("asset graph walk")));
        WG_TRY(m_staging.initialize(static_cast<usize>(desc.staging_budget), usize{desc.max_loads} * 2));
        WG_TRY(m_loads.try_reserve(desc.max_loads, WG_ALLOC_META("asset loads")));
        WG_TRY(m_active.try_reserve(desc.max_loads, WG_ALLOC_META("asset loads")));
        WG_TRY(m_group_entries.try_reserve(desc.max_group_entries, WG_ALLOC_META("asset group entries")));
        WG_TRY(m_requests.initialize({.allocator = m_allocator, .capacity = usize{desc.max_loads} * 2}));
        WG_TRY(m_tasks.initialize({.allocator = m_allocator, .capacity = desc.max_loads}));
        if (asset_count) {
            WG_TRY(m_data_loader.initialize(asset_count));
            WG_TRY(m_records.try_reserve(asset_count, WG_ALLOC_META("asset records")));
            WG_TRY(m_assets_by_handle.try_reserve(asset_count, WG_ALLOC_META("asset handles")));
            m_records.resize(asset_count);
        }

        return {};
    }

    void AssetStore::update() noexcept {
        WG_PROFILE_FUNCTION();
        ++m_update_count;
        poll_requests();
        poll_tasks();
        submit_work();
        finish_loads();
        end_cancelled_loads();
        check_budget();
        retry_blocked_levels();
        start_loads();
        submit_work();
    }

    void AssetStore::retain(u32 asset, Priority priority) noexcept {
        const usize base = m_stack.size();
        m_stack.push_back(asset);
        while (m_stack.size() > base) {
            const u32 current = m_stack.back();
            m_stack.pop_back();
            if (m_records[current].retain_count++) {
                raise_priority(current, priority);
                continue;
            }

            activate(current, priority);
            for (const ManifestDependency& dependency : m_graph.get_dependencies(current)) {
                if (!dependency.on_demand) {
                    m_stack.push_back(dependency.asset);
                }
            }
        }
    }

    void AssetStore::release(u32 asset) noexcept {
        const usize base = m_stack.size();
        m_stack.push_back(asset);
        while (m_stack.size() > base) {
            const u32 current = m_stack.back();
            m_stack.pop_back();
            WG_VERIFY(m_records[current].retain_count);
            if (--m_records[current].retain_count) {
                continue;
            }

            // Assets enter the released list before their dependencies, so they are also unloaded first.
            deactivate(current);
            for (const ManifestDependency& dependency : m_graph.get_dependencies(current)) {
                if (!dependency.on_demand) {
                    m_stack.push_back(dependency.asset);
                }
            }
        }
    }

    void AssetStore::raise_priority(u32 asset, Priority priority) noexcept {
        const usize base = m_stack.size();
        m_stack.push_back(asset);
        while (m_stack.size() > base) {
            const u32    current = m_stack.back();
            AssetRecord& record  = m_records[current];
            m_stack.pop_back();
            if (record.state != AssetState::Loading || record.priority <= priority) {
                continue;
            }

            record.priority = priority;
            if (record.list != static_cast<u8>(ListId::None)) {
                unlink(current);
                link(current, to_list(ListId::Assets, priority));
            } else if (record.load) {
                for (const io::IoRequestHandle request : m_loads.get(record.load).requests) {
                    m_async_io.set_priority(request, priority);
                }
            }

            for (const ManifestDependency& dependency : m_graph.get_dependencies(current)) {
                if (!dependency.on_demand) {
                    m_stack.push_back(dependency.asset);
                }
            }
        }
    }

    void AssetStore::set_wanted_level(u32 asset, u32 level, Priority priority) noexcept {
        AssetRecord& record   = m_records[asset];
        record.wanted_level   = std::min(level, get_level_count(asset));
        record.level_priority = priority;
        update_level_list(asset);
    }

    const AssetRecord& AssetStore::get_record(AssetIndex asset) const noexcept {
        return m_records[to_index(asset)];
    }

    u32 AssetStore::get_level_count(u32 asset) const noexcept {
        const u32 pieces = m_graph.get_asset(asset).piece_count;
        return pieces > 2 ? pieces - 2 : 0;
    }

    AssetIndex AssetStore::find(const HandleKey& key) const noexcept {
        const u32* asset = m_assets_by_handle.find(key);
        return asset ? static_cast<AssetIndex>(*asset) : AssetIndex::Invalid;
    }

    const void* AssetStore::get_data(StringId type, RawHandle handle) const noexcept {
        const DataLoader::Slot& slot = m_data_loader.get(handle);
        WG_VERIFY(m_graph.get_asset(to_index(slot.asset)).type == type, "The handle belongs to another asset type");
        WG_VERIFY(slot.description, "The asset is not ready");
        return slot.description;
    }

    AssetStats AssetStore::get_stats() const noexcept {
        AssetStats stats{
            .memory_size    = m_memory_size,
            .staging_size   = m_staging.used(),
            .loaded_count   = m_loaded_count,
            .released_count = m_lists[to_list(ListId::Released)].count,
            .active_loads   = static_cast<u32>(m_active.size()),
        };
        for (usize i = 0; i < to_list(ListId::Released); ++i) {
            stats.waiting_loads += m_lists[i].count;
        }

        return stats;
    }

    void AssetStore::link(u32 asset, u32 list) noexcept {
        AssetRecord& record = m_records[asset];
        List&        target = m_lists[list];
        WG_ASSERT(record.list == static_cast<u8>(ListId::None));
        record.list     = static_cast<u8>(list);
        record.previous = target.last;
        record.next     = NO_ASSET;
        if (target.last == NO_ASSET) {
            target.first = asset;
        } else {
            m_records[target.last].next = asset;
        }

        target.last = asset;
        ++target.count;
    }

    void AssetStore::unlink(u32 asset) noexcept {
        AssetRecord& record = m_records[asset];
        if (record.list == static_cast<u8>(ListId::None)) {
            return;
        }

        List& list = m_lists[record.list];
        if (record.previous == NO_ASSET) {
            list.first = record.next;
        } else {
            m_records[record.previous].next = record.next;
        }

        if (record.next == NO_ASSET) {
            list.last = record.previous;
        } else {
            m_records[record.next].previous = record.previous;
        }

        --list.count;
        record.list = static_cast<u8>(ListId::None);
    }

    /** @brief Start using an asset that nothing needed before. */
    void AssetStore::activate(u32 asset, Priority priority) noexcept {
        AssetRecord& record = m_records[asset];
        if (record.state == AssetState::Ready) {
            unlink(asset);
            update_level_list(asset);
            return;
        }

        record.state             = AssetState::Loading;
        record.priority          = priority;
        record.failure           = {};
        record.failed_dependency = NO_ASSET;
        record.unready_count     = 0;
        u32 cause                = NO_ASSET;
        for (const ManifestDependency& dependency : m_graph.get_dependencies(asset)) {
            const AssetState state = m_records[dependency.asset].state;
            if (!dependency.on_demand && state != AssetState::Ready) {
                ++record.unready_count;
                if (state == AssetState::Failed) {
                    cause = dependency.asset;
                }
            }
        }

        Status status = cause == NO_ASSET ? Status{} : m_records[cause].failure;
        if (const Status slot_status = acquire_slots(asset, cause); !slot_status) {
            status = slot_status;
        }

        if (!status) {
            mark_failed(asset, status, cause);
            fail_dependents(asset);
        } else {
            link(asset, to_list(ListId::Assets, priority));
        }
    }

    /** @brief Stop using an asset. Keep it in memory if it is ready. */
    void AssetStore::deactivate(u32 asset) noexcept {
        AssetRecord& record = m_records[asset];
        unlink(asset);
        if (record.load) {
            cancel_load(m_loads.get(record.load));
        }

        if (record.state == AssetState::Ready) {
            record.wanted_level   = 0;
            record.level_blocked  = false;
            record.release_update = m_update_count;
            m_has_new_room        = true;
            link(asset, to_list(ListId::Released));
        } else {
            unload(asset);
        }
    }

    /** @brief Mark a finished asset as ready, followed by all assets that waited only for it. */
    void AssetStore::publish(u32 asset) noexcept {
        if (m_records[asset].unready_count) {
            return;
        }

        const usize base = m_stack.size();
        m_stack.push_back(asset);
        while (m_stack.size() > base) {
            const u32 current = m_stack.back();
            m_stack.pop_back();
            m_records[current].state = AssetState::Ready;
            update_level_list(current);
            for (const u32 dependent : m_graph.get_dependents(current)) {
                AssetRecord& record = m_records[dependent];
                if (record.state == AssetState::Loading && !--record.unready_count && record.is_finished) {
                    m_stack.push_back(dependent);
                }
            }
        }
    }

    /** @brief Mark an asset as failed, followed by all assets that need it. */
    void AssetStore::fail(u32 asset, Status status) noexcept {
        WG_LOG_ERROR(LOG_ASSET, "Cannot load asset {}: {}", m_graph.get_id(asset).uuid(), status);
        mark_failed(asset, status, NO_ASSET);
        fail_dependents(asset);
    }

    void AssetStore::fail_dependents(u32 asset) noexcept {
        const Status status = m_records[asset].failure;
        const usize  base   = m_stack.size();
        m_stack.push_back(asset);
        while (m_stack.size() > base) {
            const u32 current = m_stack.back();
            m_stack.pop_back();
            for (const u32 dependent : m_graph.get_dependents(current)) {
                if (m_records[dependent].state == AssetState::Loading) {
                    mark_failed(dependent, status, current);
                    m_stack.push_back(dependent);
                }
            }
        }
    }

    void AssetStore::mark_failed(u32 asset, Status status, u32 cause) noexcept {
        AssetRecord& record      = m_records[asset];
        record.state             = AssetState::Failed;
        record.failure           = status;
        record.failed_dependency = cause;
        unlink(asset);
        if (record.load) {
            cancel_load(m_loads.get(record.load));
        }
    }

    /** @brief Remove an unused asset from memory. A running load does the rest when it ends. */
    void AssetStore::unload(u32 asset) noexcept {
        AssetRecord& record = m_records[asset];
        unlink(asset);
        record.state = AssetState::Unloaded;
        if (record.is_finished) {
            record.loader->unload(record.handle);
            m_allocator.deallocate(record.block);
            m_memory_size -= record.memory_size;
            --m_loaded_count;
            record.block        = nullptr;
            record.description  = nullptr;
            record.block_size   = 0;
            record.memory_size  = 0;
            record.loaded_level = 0;
            record.wanted_level = 0;
            record.is_finished  = false;
            record.level_failed = false;
            m_has_new_room      = true;
        }

        if (!record.load) {
            release_slots(asset);
        }
    }

    /** @brief Queue the next level, or offer excess levels for removal. */
    void AssetStore::update_level_list(u32 asset) noexcept {
        AssetRecord& record = m_records[asset];
        if (record.state != AssetState::Ready || !record.retain_count) {
            return;
        }

        if (record.load) {
            AssetLoad& load = m_loads.get(record.load);
            if (load.level > record.wanted_level) {
                cancel_load(load);
            } else {
                m_async_io.set_priority(load.requests[1], record.level_priority);
            }

            return;
        }

        unlink(asset);
        if (record.wanted_level < record.loaded_level) {
            m_has_new_room = true;
            link(asset, to_list(ListId::Excess));
        } else if (record.wanted_level > record.loaded_level && !record.level_failed) {
            link(
                asset,
                record.level_blocked ? to_list(ListId::Blocked) : to_list(ListId::Levels, record.level_priority)
            );
        }
    }

    /**
     * @brief Reserve the slots of an asset and of everything it refers to, so its data can be completed.
     * @param[out] out_cause Reference without a slot. Unchanged on success and none if the asset itself has no slot.
     */
    Status AssetStore::acquire_slots(u32 asset, u32& out_cause) noexcept {
        if (m_records[asset].has_slots) {
            return {};
        }

        m_records[asset].has_slots = true;
        Status status              = acquire_slot(asset);
        if (!status) {
            out_cause = NO_ASSET;
        }

        for (const ManifestDependency& dependency : m_graph.get_dependencies(asset)) {
            const Status dependency_status = acquire_slot(dependency.asset);
            if (status && !dependency_status) {
                status    = dependency_status;
                out_cause = dependency.asset;
            }
        }

        return status;
    }

    Status AssetStore::acquire_slot(u32 asset) noexcept {
        AssetRecord& record = m_records[asset];
        ++record.slot_users;
        if (record.handle) {
            return {};
        }

        const StringId type = m_graph.get_asset(asset).type;
        if (!record.loader) {
            const LoaderRegistry::Entry* entry = m_loaders.find(type);
            if (!entry) {
                WG_LOG_ERROR(LOG_ASSET, "Asset {} has an unknown type", m_graph.get_id(asset).uuid());
                return StatusCode::VersionMismatch;
            }

            record.loader = entry->loader ? entry->loader : &m_data_loader;
        }

        record.handle = record.loader->reserve(static_cast<AssetIndex>(asset));
        if (!record.handle) {
            WG_LOG_ERROR(LOG_ASSET, "No free slot for asset {}", m_graph.get_id(asset).uuid());
            return StatusCode::OutOfCapacity;
        }

        m_assets_by_handle.insert(HandleKey{type, record.handle.bits}, asset);
        return {};
    }

    void AssetStore::release_slots(u32 asset) noexcept {
        if (!m_records[asset].has_slots) {
            return;
        }

        m_records[asset].has_slots = false;
        release_slot(asset);
        for (const ManifestDependency& dependency : m_graph.get_dependencies(asset)) {
            release_slot(dependency.asset);
        }
    }

    void AssetStore::release_slot(u32 asset) noexcept {
        AssetRecord& record = m_records[asset];
        if (--record.slot_users || !record.handle) {
            return;
        }

        m_assets_by_handle.remove(HandleKey{m_graph.get_asset(asset).type, record.handle.bits});
        record.loader->free_slot(record.handle);
        record.handle = {};
    }

    void AssetStore::start_loads() noexcept {
        for (u32 priority = 0; priority < io::PRIORITY_COUNT; ++priority) {
            if (!start_assets(to_list(ListId::Assets) + priority)
                || !start_levels(to_list(ListId::Levels) + priority)) {
                return;
            }
        }
    }

    /** @brief Start waiting assets in order. Return false if there is no room for the next one. */
    bool AssetStore::start_assets(u32 list) noexcept {
        for (u32 asset = m_lists[list].first; asset != NO_ASSET;) {
            const u32 next = m_records[asset].next;
            if (m_records[asset].load) {
                // A cancelled load still has to end.
                asset = next;
                continue;
            }

            switch (start_load(asset, 0)) {
                case StartResult::Started:
                    unlink(asset);
                    asset = next;
                    break;
                case StartResult::Full:
                    return false;
                case StartResult::TooLarge:
                    // Failing can remove more assets from the list.
                    fail(asset, StatusCode::OutOfCapacity);
                    asset = m_lists[list].first;
                    break;
            }
        }

        return true;
    }

    /** @brief Start waiting levels in order. Return false if there is no staging memory for the next one. */
    bool AssetStore::start_levels(u32 list) noexcept {
        while (m_lists[list].count) {
            const u32    asset  = m_lists[list].first;
            AssetRecord& record = m_records[asset];
            const u32    level  = record.loaded_level + 1;
            const u32    size   = m_graph.get_piece(asset, level + 1).size;
            if (!make_room(size)) {
                return true;
            }

            switch (start_load(asset, level)) {
                case StartResult::Started:
                    m_expected_size += size;
                    break;
                case StartResult::Full:
                    return false;
                case StartResult::TooLarge:
                    WG_LOG_ERROR(LOG_ASSET, "Cannot load level {} of asset {}", level, m_graph.get_id(asset).uuid());
                    record.level_failed = true;
                    break;
            }

            unlink(asset);
        }

        return true;
    }

    AssetStore::StartResult AssetStore::start_load(u32 asset, u32 level) noexcept {
        AssetRecord&         record      = m_records[asset];
        const u32            piece_count = m_graph.get_asset(asset).piece_count;
        const ManifestPiece& first       = m_graph.get_piece(asset, level ? level + 1 : 0);
        const ManifestPiece* part        = level || piece_count > 1 ? &m_graph.get_piece(asset, level + 1) : nullptr;

        PieceLoad description;
        PieceLoad part_load;
        if (!level) {
            description.blocks = m_graph.get_blocks(first);
        }

        if (part) {
            part_load.blocks = m_graph.get_blocks(*part);
        }

        const usize description_stored = get_stored_size(description.blocks);
        const usize part_stored        = get_stored_size(part_load.blocks);
        const usize handle_count       = level ? 0 : m_graph.get_dependencies(asset).size();
        const usize description_size   = level ? 0 : align_size(first.size);
        const usize handles_size       = align_size(handle_count * sizeof(u64));
        const usize part_size          = part ? part->size : 0;
        const usize stored_size        = description_stored + part_stored;
        const usize unpacked_size      = description_size + handles_size + part_size;
        if (align_size(stored_size) + align_size(unpacked_size) > m_staging.capacity()) {
            WG_LOG_ERROR(
                LOG_ASSET,
                "Asset {} needs {} bytes of staging memory, but the budget is {}",
                m_graph.get_id(asset).uuid(),
                stored_size + unpacked_size,
                m_staging.capacity()
            );
            return StartResult::TooLarge;
        }

        if (m_loads.full()) {
            return StartResult::Full;
        }

        const Span<byte> stored   = m_staging.try_allocate(stored_size);
        const Span<byte> unpacked = stored.empty() ? Span<byte>() : m_staging.try_allocate(unpacked_size);
        if (unpacked.empty()) {
            m_staging.release(stored);
            return StartResult::Full;
        }

        const Handle<AssetLoad> handle = m_loads.emplace();
        AssetLoad&              load   = m_loads.get(handle);
        load.store                     = this;
        load.loader                    = record.loader;
        load.asset                     = asset;
        load.level                     = level;
        load.handle                    = record.handle;
        load.root                      = record.description;
        load.stored                    = stored;
        load.unpacked                  = unpacked;
        load.description               = description;
        load.part                      = part_load;
        load.description.stored        = stored.first(description_stored);
        load.part.stored               = stored.subspan(description_stored);
        load.part.unpacked             = unpacked.last(part_size);
        if (!level) {
            load.description.unpacked = unpacked.first(first.size);
            load.handles              = {reinterpret_cast<u64*>(unpacked.data() + description_size), handle_count};
        }

        load.file             = m_source->get_file(first.package);
        load.owns_file        = !load.file;
        load.stage            = load.file ? LoadStage::Read : LoadStage::Open;
        load.remaining_blocks = static_cast<u32>(description.blocks.size() + part_load.blocks.size());
        record.load           = handle;
        m_active.push_back(handle);
        return StartResult::Started;
    }

    void AssetStore::poll_requests() noexcept {
        std::array<io::Completion, 32> completions;
        while (const usize count = m_requests.poll(completions)) {
            for (const io::Completion& completion : Span<const io::Completion>(completions).first(count)) {
                accept(completion);
            }
        }
    }

    void AssetStore::poll_tasks() noexcept {
        std::array<jobs::Completion, 32> completions;
        while (const usize count = m_tasks.poll(completions)) {
            for (const jobs::Completion& completion : Span<const jobs::Completion>(completions).first(count)) {
                accept(completion);
            }
        }
    }

    void AssetStore::accept(const io::Completion& completion) noexcept {
        AssetLoad& load = m_loads.get(to_handle<AssetLoad>({completion.user_data}));
        if (completion.file) {
            load.file = completion.file;
        }

        complete_pending(load, completion.status);
    }

    void AssetStore::accept(const jobs::Completion& completion) noexcept {
        complete_pending(m_loads.get(to_handle<AssetLoad>({completion.user_data})), completion.status);
    }

    /** @brief Record the end of a request or task and move on after the last one of a stage. */
    void AssetStore::complete_pending(AssetLoad& load, Status status) noexcept {
        if (load.status && !status) {
            load.status = status;
        }

        if (--load.pending || load.cancelled) {
            return;
        }

        if (load.status) {
            load.stage = static_cast<LoadStage>(static_cast<u8>(load.stage) + 1);
        } else {
            fail_load(load, load.status);
        }
    }

    void AssetStore::submit_work() noexcept {
        for (const Handle<AssetLoad> handle : m_active) {
            AssetLoad& load = m_loads.get(handle);
            if (load.pending || load.cancelled || load.stage == LoadStage::Finish) {
                continue;
            }

            const Status status = submit_stage(load, handle);
            if (!status && status != StatusCode::OutOfCapacity) {
                fail_load(load, status);
            }
        }
    }

    /** @brief Start the work of the current stage. Return OutOfCapacity to try again in the next update. */
    Status AssetStore::submit_stage(AssetLoad& load, Handle<AssetLoad> handle) noexcept {
        const AssetRecord& record   = m_records[load.asset];
        const Priority     priority = load.level ? record.level_priority : record.priority;
        switch (load.stage) {
            case LoadStage::Open: {
                const u32 package = m_graph.get_piece(load.asset, load.level ? load.level + 1 : 0).package;
                WG_TRY(m_async_io.submit(
                    io::OpenDesc{
                        .path      = m_source->get_path(package),
                        .priority  = priority,
                        .queue     = &m_requests,
                        .user_data = handle.hash(),
                    },
                    &load.requests[1]
                ));
                load.pending = 1;
                break;
            }
            case LoadStage::Read: {
                std::array<io::ReadDesc, 2> reads;
                usize                       count = 0;
                for (const PieceLoad* piece : {&load.description, &load.part}) {
                    if (!piece->blocks.empty()) {
                        reads[count++] = {
                            .file        = load.file,
                            .offset      = piece->blocks.front().offset,
                            .destination = piece->stored,
                            .priority    = priority,
                            .queue       = &m_requests,
                            .user_data   = handle.hash(),
                        };
                    }
                }

                WG_TRY(m_async_io.submit(
                    Span<const io::ReadDesc>(reads).first(count),
                    Span<io::IoRequestHandle>(load.requests).last(count)
                ));
                load.pending = static_cast<u32>(count);
                break;
            }
            case LoadStage::Prepare:
                WG_TRY(m_jobs.submit(
                    {
                        .function  = &run_prepare,
                        .data      = &load,
                        .count     = load.remaining_blocks.load(std::memory_order_relaxed),
                        .grain     = 1,
                        .priority  = static_cast<jobs::Priority>(priority),
                        .queue     = &m_tasks,
                        .user_data = handle.hash(),
                    },
                    &load.task
                ));
                load.pending = 1;
                break;
            case LoadStage::Finish:
                break;
        }

        return {};
    }

    void AssetStore::finish_loads() noexcept {
        const platform::TimePoint begin = platform::Clock::now();
        for (usize i = 0; i < m_active.size();) {
            AssetLoad& load = m_loads.get(m_active[i]);
            if (load.cancelled || load.stage != LoadStage::Finish) {
                ++i;
                continue;
            }

            const Result<LoadStep> step = load.loader->finish({
                .handle      = load.handle,
                .asset       = static_cast<AssetIndex>(load.asset),
                .description = load.root,
                .part        = load.part.unpacked,
                .level       = load.level,
                .system      = &m_owner,
            });
            if (step && step.value() == LoadStep::Done) {
                const u32 asset = load.asset;
                complete_load(load);
                end_load(i);
                if (m_records[asset].state == AssetState::Loading) {
                    publish(asset);
                }
            } else {
                // A load without memory continues in the next update, if something else can go.
                if (!step && (step.status() != StatusCode::OutOfCapacity || !make_room_in(*load.loader))) {
                    fail_load(load, step.status());
                }

                ++i;
            }

            if (platform::Clock::now() - begin >= m_update_budget) {
                return;
            }
        }
    }

    /** @brief Hand the results of a finished load to its record. */
    void AssetStore::complete_load(AssetLoad& load) noexcept {
        AssetRecord& record = m_records[load.asset];
        record.loaded_level = load.level;
        if (!load.level) {
            record.block       = load.block;
            record.block_size  = load.block_size;
            record.description = load.root;
            record.is_finished = true;
            ++m_loaded_count;
        }

        load.done = true;
        update_memory_size(record);
    }

    void AssetStore::fail_load(AssetLoad& load, Status status) noexcept {
        cancel_load(load);
        if (load.level && status == StatusCode::OutOfCapacity) {
            m_records[load.asset].level_blocked = true;
        } else if (load.level) {
            WG_LOG_ERROR(
                LOG_ASSET,
                "Cannot load level {} of asset {}: {}",
                load.level,
                m_graph.get_id(load.asset).uuid(),
                status
            );
            m_records[load.asset].level_failed = true;
        } else {
            fail(load.asset, status);
        }
    }

    void AssetStore::cancel_load(AssetLoad& load) noexcept {
        if (load.cancelled) {
            return;
        }

        load.cancelled = true;
        if (load.pending) {
            for (const io::IoRequestHandle request : load.requests) {
                m_async_io.cancel(request);
            }

            m_jobs.cancel(load.task);
        }
    }

    void AssetStore::end_cancelled_loads() noexcept {
        for (usize i = 0; i < m_active.size();) {
            const AssetLoad& load = m_loads.get(m_active[i]);
            if (load.cancelled && !load.pending) {
                end_load(i);
            } else {
                ++i;
            }
        }
    }

    /** @brief Free everything that a load still owns and let its asset continue. */
    void AssetStore::end_load(usize active_index) noexcept {
        const Handle<AssetLoad> handle = m_active[active_index];
        AssetLoad&              load   = m_loads.get(handle);
        const u32               asset  = load.asset;
        const u32               level  = load.level;
        AssetRecord&            record = m_records[asset];
        if (!load.done) {
            if (load.prepared && level) {
                load.loader->trim(load.handle, record.loaded_level);
            } else if (load.prepared) {
                load.loader->unload(load.handle);
            }

            m_allocator.deallocate(load.block);
        }

        if (load.owns_file && load.file) {
            m_files.close(load.file);
        }

        if (level) {
            m_expected_size -= m_graph.get_piece(asset, level + 1).size;
        }

        m_staging.release(load.stored);
        m_staging.release(load.unpacked);
        m_active.remove_at(active_index);
        m_loads.destroy(handle);
        record.load = {};
        if (record.state == AssetState::Unloaded) {
            release_slots(asset);
        } else if (level) {
            update_level_list(asset);
        }
    }

    /** @brief Remove unneeded data until the size fits into the budget. Return false if it does not. */
    bool AssetStore::make_room(u64 size) noexcept {
        while (m_memory_budget && m_memory_size + m_expected_size + size > m_memory_budget) {
            const u32 released = m_lists[to_list(ListId::Released)].first;
            const u32 excess   = m_lists[to_list(ListId::Excess)].first;
            if (released != NO_ASSET && can_unload(released)) {
                unload(released);
            } else if (excess != NO_ASSET) {
                trim_excess(excess);
            } else {
                return false;
            }
        }

        return true;
    }

    bool AssetStore::unload_unused() noexcept {
        for (u32 asset = m_lists[to_list(ListId::Released)].first; asset != NO_ASSET;) {
            const u32 next = m_records[asset].next;
            if (can_unload(asset)) {
                unload(asset);
            }

            asset = next;
        }

        return m_lists[to_list(ListId::Released)].count == 0;
    }

    /** @brief Remove the levels of an asset that nobody wants. */
    void AssetStore::trim_excess(u32 asset) noexcept {
        AssetRecord& record = m_records[asset];
        record.loader->trim(record.handle, record.wanted_level);
        record.loaded_level = record.wanted_level;
        update_memory_size(record);
        unlink(asset);
    }

    /**
     * @brief Return whether nothing uses a released asset any more.
     *
     * Rendering draws the previous frame. The removal of an object that used the asset is collected after the next
     * update at the latest and applied after the one that follows.
     */
    bool AssetStore::can_unload(u32 asset) const noexcept {
        constexpr u64 WAITING_UPDATES = 2;
        return !m_records[asset].load && m_update_count > m_records[asset].release_update + WAITING_UPDATES;
    }

    /**
     * @brief Remove one unneeded object or level of a loader that ran out of memory.
     * @return False if it has none. True if one is gone or can go in one of the next updates.
     */
    bool AssetStore::make_room_in(const AssetLoader& loader) noexcept {
        bool has_waiting = false;
        for (u32 asset = m_lists[to_list(ListId::Released)].first; asset != NO_ASSET; asset = m_records[asset].next) {
            if (m_records[asset].loader != &loader) {
                continue;
            }

            if (can_unload(asset)) {
                unload(asset);
                return true;
            }

            has_waiting = true;
        }

        for (u32 asset = m_lists[to_list(ListId::Excess)].first; asset != NO_ASSET; asset = m_records[asset].next) {
            if (m_records[asset].loader == &loader) {
                trim_excess(asset);
                return true;
            }
        }

        return has_waiting;
    }

    void AssetStore::retry_blocked_levels() noexcept {
        if (!m_has_new_room) {
            return;
        }

        m_has_new_room = false;
        while (m_lists[to_list(ListId::Blocked)].count) {
            const u32 asset                = m_lists[to_list(ListId::Blocked)].first;
            m_records[asset].level_blocked = false;
            update_level_list(asset);
        }
    }

    void AssetStore::check_budget() noexcept {
        const bool is_over = !make_room(0) && m_memory_size > m_memory_budget;
        if (is_over && !m_is_over_budget) {
            WG_LOG_WARNING(
                LOG_ASSET,
                "Assets in use take {} bytes, but the budget is {}. Finer levels wait for free memory",
                m_memory_size,
                m_memory_budget
            );
        }

        m_is_over_budget = is_over;
    }

    void AssetStore::update_memory_size(AssetRecord& record) noexcept {
        m_memory_size -= record.memory_size;
        record.memory_size = record.block_size + record.loader->get_memory_size(record.handle);
        m_memory_size += record.memory_size;
    }

    /** @brief Unpack blocks in any order. The worker that finishes the last one continues with the whole asset. */
    void AssetStore::run_prepare(jobs::JobContext& context, void* data) noexcept {
        auto& load              = *static_cast<AssetLoad*>(data);
        const auto [begin, end] = context.get_range();
        const u32 first         = static_cast<u32>(load.description.blocks.size());
        for (u32 i = begin; i < end; ++i) {
            const Status status = i < first ? unpack_block(load.description, i) : unpack_block(load.part, i - first);
            if (!status) {
                context.fail(status);
                return;
            }
        }

        const u32 count = end - begin;
        if (load.remaining_blocks.fetch_sub(count, std::memory_order_acq_rel) == count) {
            if (const Status status = load.store->prepare(load, context.get_scratch()); !status) {
                context.fail(status);
            }
        }
    }

    Status AssetStore::prepare(AssetLoad& load, ScratchAllocator& scratch) const noexcept {
        if (!load.level) {
            WG_TRY(open_description(load));
        }

        load.prepared = true;
        return load.loader->prepare({
            .handle      = load.handle,
            .asset       = static_cast<AssetIndex>(load.asset),
            .description = load.root,
            .part        = load.part.unpacked,
            .level       = load.level,
            .scratch     = &scratch,
        });
    }

    /** @brief Move the description to its final memory and replace its references with handles. */
    Status AssetStore::open_description(AssetLoad& load) const noexcept {
        const Span<const byte> source = load.description.unpacked;
        schema::BlockHeader    header{};
        if (source.size() < sizeof(header)) {
            return StatusCode::CorruptData;
        }

        std::memcpy(&header, source.data(), sizeof(header));
        if (header.type != m_graph.get_asset(load.asset).type) {
            return StatusCode::VersionMismatch;
        }

        const usize count = header.asset_count;
        if (count > load.handles.size() || count > (source.size() - sizeof(header)) / sizeof(schema::AssetRecord)) {
            return StatusCode::CorruptData;
        }

        const Span<const ManifestDependency> dependencies = m_graph.get_dependencies(load.asset);
        for (usize i = 0; i < count; ++i) {
            schema::AssetRecord reference;
            std::memcpy(
                &reference,
                source.data() + sizeof(header) + i * sizeof(schema::AssetRecord),
                sizeof(reference)
            );
            const u32  asset = to_index(m_graph.find(reference.id));
            const auto it    = std::ranges::lower_bound(dependencies, asset, {}, &ManifestDependency::asset);
            if (it == dependencies.end() || it->asset != asset || m_graph.get_asset(asset).type != reference.type) {
                return StatusCode::CorruptData;
            }

            load.handles[i] = m_records[asset].handle.bits;
        }

        load.block = static_cast<byte*>(m_allocator.try_allocate(source.size(), WG_ALLOC_META("asset description")));
        if (!load.block) {
            return StatusCode::OutOfMemory;
        }

        load.block_size = source.size();
        std::memcpy(load.block, source.data(), source.size());
        return schema::load({load.block, load.block_size}, m_types, {.assets = load.handles.first(count)}, load.root);
    }

} // namespace wmoge::asset::detail
