// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "asset_graph_internal.hpp"
#include "data_loader_internal.hpp"
#include "staging_arena_internal.hpp"

#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/jobs/job_system.hpp>

#include <array>
#include <atomic>

namespace wmoge::asset::detail {

    inline constexpr u32 NO_ASSET = to_index(AssetIndex::Invalid);

    class AssetStore;

    /** @brief Lists of records. A record is in at most one of them. The first six are indexed by priority. */
    enum class ListId : u8 {
        Assets   = 0, ///< Requested assets that wait for their first load.
        Levels   = 3, ///< Ready assets that wait for a finer level.
        Released = 6, ///< Loaded assets without a user, longest released first.
        Excess   = 7, ///< Used assets with finer levels than wanted.
        Blocked  = 8, ///< Ready assets whose next level did not fit into the memory of its loader.
        None     = 9,
    };

    enum class LoadStage : u8 {
        Open,    ///< Open the file, unless the source keeps it open.
        Read,    ///< Read stored blocks.
        Prepare, ///< Check, decompress and prepare on background workers.
        Finish,  ///< Call the loader on the main thread.
    };

    /** @brief Description or part of one load. */
    struct PieceLoad {
        Span<const ManifestBlock> blocks;
        Span<byte>                stored;
        Span<byte>                unpacked;
    };

    /** @brief Asset or level on its way into memory. Background work uses it until `pending` is zero. */
    struct AssetLoad {
        const AssetStore*                  store     = nullptr;
        AssetLoader*                       loader    = nullptr;
        u32                                asset     = NO_ASSET;
        u32                                level     = 0;
        LoadStage                          stage     = LoadStage::Open;
        bool                               cancelled = false; ///< Ends as soon as nothing is pending.
        bool                               done      = false; ///< The record owns the results.
        bool                               owns_file = false;
        bool                               prepared  = false; ///< The loader was called and must clean up.
        u32                                pending   = 0;     ///< Running requests and tasks.
        Status                             status;
        io::FileHandle                     file;
        std::array<io::IoRequestHandle, 2> requests;
        jobs::TaskHandle                   task;
        PieceLoad                          description; ///< Without blocks for levels.
        PieceLoad                          part;        ///< Without blocks if the asset has no parts.
        Span<byte>                         stored;      ///< Staging memory of the stored blocks.
        Span<byte>                         unpacked;    ///< Staging memory of description, handles and part.
        Span<u64>                          handles;     ///< Room for the handles of all dependencies.
        std::atomic<u32>                   remaining_blocks{0};
        RawHandle                          handle;
        byte*                              block      = nullptr; ///< Final memory of the description.
        const void*                        root       = nullptr; ///< Value inside the block.
        usize                              block_size = 0;
    };

    struct AssetRecord {
        AssetLoader*      loader = nullptr; ///< Resolved by the first use.
        RawHandle         handle;           ///< Valid while `slot_users` is positive.
        byte*             block             = nullptr;
        const void*       description       = nullptr;
        u64               block_size        = 0;
        u64               memory_size       = 0;
        u32               retain_count      = 0; ///< Groups and assets that need this one.
        u32               slot_users        = 0; ///< Records that refer to the slot, including this one.
        u32               unready_count     = 0; ///< Ordinary dependencies that are not ready.
        u32               failed_dependency = NO_ASSET;
        u32               next              = NO_ASSET;
        u32               previous          = NO_ASSET;
        Handle<AssetLoad> load;
        Status            failure;
        u64               release_update = 0; ///< Number of the last update before the release.
        u32               loaded_level   = 0;
        u32               wanted_level   = 0;
        AssetState        state          = AssetState::Unloaded;
        Priority          priority       = Priority::Normal;
        Priority          level_priority = Priority::Normal;
        u8                list           = static_cast<u8>(ListId::None);
        bool              has_slots      = false; ///< Holds its own slot and those of its dependencies.
        bool              is_finished    = false; ///< The object exists, even if dependencies are missing.
        bool              level_failed   = false; ///< Stop trying to load finer levels.
        bool              level_blocked  = false; ///< The next level waits until its loader has free memory.
    };

    struct GroupEntry {
        u32                asset = NO_ASSET;
        Handle<GroupEntry> next;
        bool               is_retained = false;
    };

    struct HandleKey {
        StringId type;
        u64      bits = 0;

        bool operator==(const HandleKey&) const noexcept = default;
    };

    struct HandleKeyHash {
        using is_avalanching = void;

        usize operator()(const HandleKey& key) const noexcept {
            return (key.bits ^ key.type.hash()) * 0x9E37'79B9'7F4A'7C15ull;
        }
    };

    /** @brief State of an asset system. Only `prepare` runs outside of the main thread. */
    class AssetStore {
    public:
        AssetStore(
            AssetSystem&                owner,
            io::AsyncIo&                async_io,
            io::FileSystem&             files,
            jobs::JobSystem&            jobs,
            const schema::TypeRegistry& types,
            const LoaderRegistry&       loaders,
            Allocator&                  allocator
        ) noexcept;
        ~AssetStore();

        AssetStore(const AssetStore&)            = delete;
        AssetStore& operator=(const AssetStore&) = delete;

        [[nodiscard]] Status initialize(const AssetSystemDesc& desc) noexcept;
        void update() noexcept;

        void retain(u32 asset, Priority priority) noexcept;
        void release(u32 asset) noexcept;
        void raise_priority(u32 asset, Priority priority) noexcept;
        void set_wanted_level(u32 asset, u32 level, Priority priority) noexcept;

        [[nodiscard]] const AssetGraph& get_graph() const noexcept { return m_graph; }
        [[nodiscard]] const AssetRecord& get_record(AssetIndex asset) const noexcept;
        [[nodiscard]] u32 get_level_count(u32 asset) const noexcept;
        [[nodiscard]] AssetIndex find(const HandleKey& key) const noexcept;
        [[nodiscard]] const void* get_data(StringId type, RawHandle handle) const noexcept;
        [[nodiscard]] AssetStats get_stats() const noexcept;

        /** @brief Return false if some released assets have to wait. */
        bool unload_unused() noexcept;
        [[nodiscard]] BoundedPool<GroupEntry>& get_group_entries() noexcept { return m_group_entries; }

    private:
        enum class StartResult : u8 {
            Started,
            Full,     ///< Try again after other loads have finished.
            TooLarge, ///< Never fits into the staging memory.
        };

        // Lists
        void link(u32 asset, u32 list) noexcept;
        void unlink(u32 asset) noexcept;

        // State of assets
        void activate(u32 asset, Priority priority) noexcept;
        void deactivate(u32 asset) noexcept;
        void publish(u32 asset) noexcept;
        void fail(u32 asset, Status status) noexcept;
        void fail_dependents(u32 asset) noexcept;
        void mark_failed(u32 asset, Status status, u32 cause) noexcept;
        void unload(u32 asset) noexcept;
        void update_level_list(u32 asset) noexcept;
        [[nodiscard]] Status acquire_slots(u32 asset, u32& out_cause) noexcept;
        [[nodiscard]] Status acquire_slot(u32 asset) noexcept;
        void release_slots(u32 asset) noexcept;
        void release_slot(u32 asset) noexcept;

        // Loads
        void start_loads() noexcept;
        [[nodiscard]] bool start_assets(u32 list) noexcept;
        [[nodiscard]] bool start_levels(u32 list) noexcept;
        [[nodiscard]] StartResult start_load(u32 asset, u32 level) noexcept;
        void poll_requests() noexcept;
        void poll_tasks() noexcept;
        void complete_pending(AssetLoad& load, Status status) noexcept;
        void submit_work() noexcept;
        [[nodiscard]] Status submit_stage(AssetLoad& load, Handle<AssetLoad> handle) noexcept;
        void finish_loads() noexcept;
        void complete_load(AssetLoad& load) noexcept;
        void fail_load(AssetLoad& load, Status status) noexcept;
        void cancel_load(AssetLoad& load) noexcept;
        void end_cancelled_loads() noexcept;
        void end_load(usize active_index) noexcept;
        void accept(const io::Completion& completion) noexcept;
        void accept(const jobs::Completion& completion) noexcept;

        // Memory
        [[nodiscard]] bool make_room(u64 size) noexcept;
        void check_budget() noexcept;
        void trim_excess(u32 asset) noexcept;
        [[nodiscard]] bool make_room_in(const AssetLoader& loader) noexcept;
        [[nodiscard]] bool can_unload(u32 asset) const noexcept;
        void retry_blocked_levels() noexcept;
        void update_memory_size(AssetRecord& record) noexcept;

        // Background work
        static void run_prepare(jobs::JobContext& context, void* data) noexcept;
        [[nodiscard]] Status prepare(AssetLoad& load, ScratchAllocator& scratch) const noexcept;
        [[nodiscard]] Status open_description(AssetLoad& load) const noexcept;

    private:
        struct List {
            u32 first = NO_ASSET;
            u32 last  = NO_ASSET;
            u32 count = 0;
        };

        AssetSystem&                           m_owner;
        io::AsyncIo&                           m_async_io;
        io::FileSystem&                        m_files;
        jobs::JobSystem&                       m_jobs;
        const schema::TypeRegistry&            m_types;
        const LoaderRegistry&                  m_loaders;
        Allocator&                             m_allocator;
        const AssetSource*                     m_source = nullptr;
        AssetGraph                             m_graph;
        DataLoader                             m_data_loader;
        StagingArena                           m_staging;
        Array<AssetRecord>                     m_records;
        Array<u32>                             m_stack; ///< Shared by all graph walks, which may nest.
        BoundedPool<AssetLoad>                 m_loads;
        Array<Handle<AssetLoad>>               m_active; ///< Loads in the order of their start.
        BoundedPool<GroupEntry>                m_group_entries;
        HashMap<HandleKey, u32, HandleKeyHash> m_assets_by_handle;
        io::CompletionQueue                    m_requests;
        jobs::CompletionQueue                  m_tasks;
        std::array<List, 9>                    m_lists;
        platform::Duration                     m_update_budget{};
        u64                                    m_memory_budget  = 0;
        u64                                    m_memory_size    = 0;
        u64                                    m_expected_size  = 0; ///< Parts of levels that are being loaded.
        u32                                    m_loaded_count   = 0;
        bool                                   m_is_over_budget = false;
        u64                                    m_update_count   = 0;
        bool                                   m_has_new_room   = false; ///< Blocked levels may fit now.
    };

} // namespace wmoge::asset::detail
