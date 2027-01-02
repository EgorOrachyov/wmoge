// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/entity_block.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/world/scene_data.generated.hpp>

namespace wmoge::asset {

    class LoaderRegistry;

} // namespace wmoge::asset

namespace wmoge::world {

    namespace detail {

        /** @brief Loaded scene, region or prefab. The views lead into the description and the memory of the loader. */
        struct LoadedFile {
            const void*       description = nullptr; ///< Null until everything is resolved.
            ecs::EntityPrefab entities;
            void*             memory      = nullptr;
            usize             memory_size = 0;
        };

        /** @brief Turns the entities of one asset type into views for the ECS. */
        class FileLoader final : public asset::AssetLoader {
        public:
            using GetEntities = const EntityData& (*)(const void* description) noexcept;

            FileLoader(const schema::TypeRegistry& types, Allocator& allocator, GetEntities get_entities) noexcept;
            ~FileLoader() override;

            [[nodiscard]] Status initialize(usize max_files) noexcept;
            void shutdown() noexcept;

            [[nodiscard]] const LoadedFile* find(asset::RawHandle handle) const noexcept {
                const LoadedFile* const file = m_files.find(asset::to_handle<LoadedFile>(handle));
                return file && file->description ? file : nullptr;
            }

            [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
            [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
            [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
            [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
            void trim(asset::RawHandle handle, u32 level) noexcept override;
            void unload(asset::RawHandle handle) noexcept override;
            void free_slot(asset::RawHandle handle) noexcept override;

        private:
            const schema::TypeRegistry& m_types;
            Allocator&                  m_allocator;
            GetEntities                 m_get_entities;
            BoundedPool<LoadedFile>     m_files;
        };

    } // namespace detail

    /** @brief Largest numbers of assets in memory, including those that are only referenced. */
    struct SceneAssetsDesc {
        u32 max_scenes  = 64;
        u32 max_regions = 1'024;
        u32 max_prefabs = 8'192;
    };

    /**
     * @brief Loaders of scenes, regions and prefabs.
     *
     * @par Lifetime
     * Outlives the asset system. In a service container, register it before the asset system.
     *
     * @par Thread safety
     * Systems of any world may look up assets, because the asset system changes them only between frames.
     */
    class SceneAssets {
    public:
        WG_ENGINE_API SceneAssets(
            asset::LoaderRegistry&      loaders,
            const schema::TypeRegistry& types,
            MemoryDomainId              memory_domain = 0
        ) noexcept;
        WG_ENGINE_API ~SceneAssets();

        SceneAssets(const SceneAssets&)            = delete;
        SceneAssets& operator=(const SceneAssets&) = delete;

        /** @brief Reserve all slots and register the loaders. */
        WG_ENGINE_API Status initialize(const SceneAssetsDesc& desc) noexcept;
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Return the entities of a prefab, or null if it is not loaded. Valid until the asset is unloaded. */
        [[nodiscard]] const ecs::EntityPrefab* find_prefab(Handle<Prefab> prefab) const noexcept {
            const detail::LoadedFile* const file = m_prefabs.find(asset::to_raw_handle(prefab));
            return file ? &file->entities : nullptr;
        }

        // Used by worlds.
        [[nodiscard]] const detail::LoadedFile* find(Handle<Scene> scene) const noexcept {
            return m_scenes.find(asset::to_raw_handle(scene));
        }

        [[nodiscard]] const detail::LoadedFile* find(Handle<Region> region) const noexcept {
            return m_regions.find(asset::to_raw_handle(region));
        }

    private:
        asset::LoaderRegistry& m_registry;
        SystemAllocator        m_allocator;
        detail::FileLoader     m_scenes;
        detail::FileLoader     m_regions;
        detail::FileLoader     m_prefabs;
    };

} // namespace wmoge::world
