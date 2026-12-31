// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/world/scene_assets.hpp>

#include "log_internal.hpp"

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/core/uuid.hpp>

#include <bit>
#include <cstring>
#include <memory>

namespace wmoge::world {

    namespace detail {

        namespace {

            template<typename Desc>
            [[nodiscard]] const EntityData& get_entities(const void* description) noexcept {
                return static_cast<const Desc*>(description)->entities;
            }

            /** @brief Whether the fields at these offsets hold zero or an index up to the limit. */
            [[nodiscard]] bool are_valid(Span<const u8> values, u32 size, Span<const u32> offsets, u64 limit) noexcept {
                for (const u32 offset : offsets) {
                    if (size < sizeof(u64) || offset > size - sizeof(u64)) {
                        return false;
                    }

                    for (usize at = offset; at < values.size(); at += size) {
                        u64 index = 0;
                        std::memcpy(&index, values.data() + at, sizeof(index));
                        if (index > limit) {
                            return false;
                        }
                    }
                }

                return true;
            }

        } // namespace

        FileLoader::FileLoader(
            const schema::TypeRegistry& types,
            Allocator&                  allocator,
            GetEntities                 get_entities
        ) noexcept
            : m_types(types),
              m_allocator(allocator),
              m_get_entities(get_entities),
              m_files(allocator) {}

        FileLoader::~FileLoader() = default;

        Status FileLoader::initialize(usize max_files) noexcept {
            return m_files.try_reserve(max_files, WG_ALLOC_META("world files"));
        }

        void FileLoader::shutdown() noexcept {
            WG_VERIFY(m_files.empty(), "The asset system must shut down before the loaders of scenes");
            m_files.release();
        }

        asset::RawHandle FileLoader::reserve(asset::AssetIndex) noexcept {
            return asset::to_raw_handle(m_files.try_emplace());
        }

        Status FileLoader::prepare(const asset::LoadContext& load) noexcept {
            const EntityData& data         = m_get_entities(load.description);
            usize             column_count = 0;
            u64               entity_count = 0;
            for (const EntityBlock& block : data.blocks) {
                column_count += block.columns.count;
                entity_count += block.entity_count;
            }

            // Prefabs are copied while systems run, where a wrong reference would be fatal.
            for (const EntityBlock& block : data.blocks) {
                for (const ComponentColumn& column : block.columns) {
                    const schema::Type* const type = m_types.find(column.type);
                    if (!type || type->layout != column.layout) {
                        WG_LOG_ERROR(
                            LOG_WORLD,
                            "The component {} is unknown or has changed since the file was cooked",
                            column.type
                        );
                        return StatusCode::VersionMismatch;
                    }

                    const Span<const u8> values = column.values.view();
                    const u32            size   = type->fields.empty() ? 0 : type->size;
                    if (values.size() != usize{block.entity_count} * size
                        || !are_valid(values, size, column.entity_references.view(), entity_count)
                        || !are_valid(values, size, column.asset_references.view(), data.assets.count)) {
                        return StatusCode::CorruptData;
                    }
                }
            }

            // Handles come first, because they need the largest alignment.
            static_assert(alignof(u64) >= alignof(ecs::EntityBlock) && alignof(u64) >= alignof(ecs::EntityColumn));
            const usize blocks_at  = data.assets.count * sizeof(u64);
            const usize columns_at = blocks_at + data.blocks.count * sizeof(ecs::EntityBlock);
            const usize size       = columns_at + column_count * sizeof(ecs::EntityColumn);
            if (!size) {
                return {};
            }

            auto* const memory =
                static_cast<byte*>(m_allocator.try_allocate(size, alignof(u64), WG_ALLOC_META("world file")));
            if (!memory) {
                return StatusCode::OutOfMemory;
            }

            auto* const handles = reinterpret_cast<u64*>(memory);
            auto* const blocks  = reinterpret_cast<ecs::EntityBlock*>(memory + blocks_at);
            auto*       column  = reinterpret_cast<ecs::EntityColumn*>(memory + columns_at);
            auto*       next    = blocks;
            std::uninitialized_value_construct_n(handles, data.assets.count);
            for (const EntityBlock& block : data.blocks) {
                std::construct_at(
                    next++,
                    ecs::EntityBlock{
                        .entity_count = block.entity_count,
                        .columns      = {column, block.columns.count},
                    }
                );
                for (const ComponentColumn& source : block.columns) {
                    std::construct_at(
                        column++,
                        ecs::EntityColumn{
                            .component         = source.type,
                            .values            = std::as_bytes(source.values.view()),
                            .entity_references = source.entity_references.view(),
                            .asset_references  = source.asset_references.view(),
                        }
                    );
                }
            }

            LoadedFile& file = m_files.get(asset::to_handle<LoadedFile>(load.handle));
            file.memory      = memory;
            file.memory_size = size;
            file.entities    = {
                .blocks        = {blocks, data.blocks.count},
                .asset_handles = {handles, data.assets.count},
            };
            return {};
        }

        Result<asset::LoadStep> FileLoader::finish(const asset::LoadContext& load) noexcept {
            LoadedFile& file   = m_files.get(asset::to_handle<LoadedFile>(load.handle));
            auto*       handle = static_cast<u64*>(file.memory);
            for (const ComponentAsset& entry : m_get_entities(load.description).assets) {
                const asset::AssetId    id(std::bit_cast<Uuid>(entry.id));
                const asset::AssetIndex index = load.system->find(id);
                const asset::RawHandle  raw   = index == asset::AssetIndex::Invalid
                                                    ? asset::RawHandle{}
                                                    : load.system->get_handle(index, StringId::from_hash(entry.type));
                if (!raw) {
                    WG_LOG_ERROR(LOG_WORLD, "The asset {} of a component is missing or has another type", id.uuid());
                    return Status(StatusCode::CorruptData);
                }

                *handle++ = raw.bits;
            }

            file.description = load.description;
            return asset::LoadStep::Done;
        }

        u64 FileLoader::get_memory_size(asset::RawHandle handle) const noexcept {
            return m_files.get(asset::to_handle<LoadedFile>(handle)).memory_size;
        }

        void FileLoader::trim(asset::RawHandle, u32) noexcept {}

        void FileLoader::unload(asset::RawHandle handle) noexcept {
            LoadedFile& file = m_files.get(asset::to_handle<LoadedFile>(handle));
            m_allocator.deallocate(file.memory);
            file = {};
        }

        void FileLoader::free_slot(asset::RawHandle handle) noexcept {
            m_files.destroy(asset::to_handle<LoadedFile>(handle));
        }

    } // namespace detail

    SceneAssets::SceneAssets(
        asset::LoaderRegistry&      loaders,
        const schema::TypeRegistry& types,
        MemoryDomainId              memory_domain
    ) noexcept
        : m_registry(loaders),
          m_allocator(memory_domain),
          m_scenes(types, m_allocator, &detail::get_entities<SceneDesc>),
          m_regions(types, m_allocator, &detail::get_entities<RegionDesc>),
          m_prefabs(types, m_allocator, &detail::get_entities<PrefabDesc>) {}

    SceneAssets::~SceneAssets() = default;

    Status SceneAssets::initialize(const SceneAssetsDesc& desc) noexcept {
        WG_TRY(m_scenes.initialize(desc.max_scenes));
        WG_TRY(m_regions.initialize(desc.max_regions));
        WG_TRY(m_prefabs.initialize(desc.max_prefabs));
        WG_TRY(m_registry.add<Scene>(m_scenes));
        WG_TRY(m_registry.add<Region>(m_regions));
        return m_registry.add<Prefab>(m_prefabs);
    }

    void SceneAssets::shutdown() noexcept {
        m_scenes.shutdown();
        m_regions.shutdown();
        m_prefabs.shutdown();
    }

} // namespace wmoge::world
