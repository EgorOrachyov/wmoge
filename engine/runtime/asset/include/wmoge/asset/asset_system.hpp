// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/schema/schema.hpp>

namespace wmoge::jobs {

    class JobSystem;

} // namespace wmoge::jobs

namespace wmoge::asset {

    class AssetSource;
    class LoaderRegistry;

    namespace detail {

        class AssetStore;
        struct GroupEntry;

    } // namespace detail

    using Priority = io::Priority;

    struct AssetSystemDesc {
        const AssetSource* source            = nullptr;                      ///< Required. Outlives the system.
        u64                memory_budget     = u64{1} << 30;                 ///< CPU and GPU bytes. Zero is unlimited.
        u64                staging_budget    = u64{64} << 20;                ///< Bytes of parts that are being loaded.
        u32                max_loads         = 64;                           ///< Descriptions and parts in flight.
        u32                max_group_entries = 16'384;                       ///< Assets in all groups together.
        platform::Duration update_budget     = std::chrono::milliseconds(1); ///< Time to finish loads per update.
    };

    struct AssetStats {
        u64 memory_size    = 0; ///< CPU and GPU bytes of all loaded assets.
        u64 staging_size   = 0; ///< Bytes of parts that are being loaded.
        u32 loaded_count   = 0; ///< Assets in memory, including released ones.
        u32 released_count = 0; ///< Loaded assets that no group needs.
        u32 active_loads   = 0;
        u32 waiting_loads  = 0; ///< Assets and levels that have not started loading.
    };

    /**
     * @brief Loads, streams and unloads the assets of one source.
     *
     * Groups decide which assets stay loaded. Nothing blocks a frame, and all storage except descriptions is reserved
     * by `initialize`.
     *
     * @par Thread safety
     * Use from the main thread only.
     */
    class AssetSystem {
    public:
        WG_ENGINE_API AssetSystem(
            io::AsyncIo&                async_io,
            io::FileSystem&             files,
            jobs::JobSystem&            jobs,
            const schema::TypeRegistry& types,
            const LoaderRegistry&       loaders,
            MemoryDomainId              memory_domain = 0
        ) noexcept;
        ~AssetSystem() { shutdown(); }

        AssetSystem(const AssetSystem&)            = delete;
        AssetSystem& operator=(const AssetSystem&) = delete;

        /** @brief Check the manifest of the source and reserve all storage. Register loaders before the first request. */
        WG_ENGINE_API Status initialize(const AssetSystemDesc& desc) noexcept;

        /** @brief Wait for running operations and unload everything. Destroy all groups before. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Start loads, finish them within the time budget and free memory. Call it once per frame. */
        WG_ENGINE_API void update() noexcept;

        /**
         * @brief State which level of a streamed asset is needed. The latest wish counts.
         * Levels load in order, so the asset keeps working. Zero needs only the base part.
         */
        WG_ENGINE_API void set_wanted_level(AssetIndex asset, u32 level, Priority priority = Priority::Normal) noexcept;

        /**
         * @brief Unload the assets that no group needs, which otherwise stay until memory gets scarce.
         * @return False if rendering may still use some of them. They can go after one of the next updates.
         */
        WG_ENGINE_API bool unload_unused() noexcept;

        /** @brief Return Invalid if the source has no such asset. */
        [[nodiscard]] WG_ENGINE_API AssetIndex find(AssetId id) const noexcept;

        /** @brief Find an asset by its public name. */
        [[nodiscard]] WG_ENGINE_API AssetIndex find(StringId name) const noexcept;

        /** @brief Return the asset behind a handle that is still in use. */
        template<typename T>
        [[nodiscard]] AssetIndex find(Handle<T> handle) const noexcept {
            return find(schema::AssetTraits<T>::TYPE, to_raw_handle(handle));
        }

        /** @brief Assets of the source. Their indices begin at zero. */
        [[nodiscard]] WG_ENGINE_API u32 get_asset_count() const noexcept;
        [[nodiscard]] WG_ENGINE_API StringId get_type(AssetIndex asset) const noexcept;
        [[nodiscard]] WG_ENGINE_API AssetId get_id(AssetIndex asset) const noexcept;
        [[nodiscard]] WG_ENGINE_API AssetState get_state(AssetIndex asset) const noexcept;

        /** @brief Return the finest level that can be used. Zero is the base part. */
        [[nodiscard]] WG_ENGINE_API u32 get_loaded_level(AssetIndex asset) const noexcept;

        /** @brief Return the finest level that exists. */
        [[nodiscard]] WG_ENGINE_API u32 get_level_count(AssetIndex asset) const noexcept;

        /** @brief Return the handle of an asset, or null if nothing refers to it or it has another type. */
        template<typename T>
        [[nodiscard]] Handle<T> get_handle(AssetIndex asset) const noexcept {
            return to_handle<T>(get_handle(asset, schema::AssetTraits<T>::TYPE));
        }

        /** @brief Return the handle of an asset whose type is known only by name, or null as above. */
        [[nodiscard]] WG_ENGINE_API RawHandle get_handle(AssetIndex asset, StringId type) const noexcept;

        /** @brief Borrow the description of a ready asset without its own runtime object. */
        template<typename T>
        [[nodiscard]] const typename schema::AssetTraits<T>::Desc& get_data(Handle<T> handle) const noexcept {
            return *static_cast<const typename schema::AssetTraits<T>::Desc*>(
                get_data(schema::AssetTraits<T>::TYPE, to_raw_handle(handle))
            );
        }

        /**
         * @brief Describe why an asset failed, starting with the cause and followed by the assets that need it.
         * The view borrows the buffer. The text is cut if it does not fit and empty if the asset did not fail.
         */
        [[nodiscard]] WG_ENGINE_API StringView format_failure(AssetIndex asset, Span<char> buffer) const noexcept;

        [[nodiscard]] WG_ENGINE_API AssetStats get_stats() const noexcept;

    private:
        friend class AssetGroup;

        [[nodiscard]] WG_ENGINE_API AssetIndex find(StringId type, RawHandle handle) const noexcept;
        [[nodiscard]] WG_ENGINE_API const void* get_data(StringId type, RawHandle handle) const noexcept;

    private:
        io::AsyncIo&                m_async_io;
        io::FileSystem&             m_files;
        jobs::JobSystem&            m_jobs;
        const schema::TypeRegistry& m_types;
        const LoaderRegistry&       m_loaders;
        SystemAllocator             m_allocator;
        detail::AssetStore*         m_store = nullptr;
    };

} // namespace wmoge::asset
