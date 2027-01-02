// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "file_content_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/world/region.hpp>
#include <wmoge/world/world.hpp>

namespace wmoge::world::detail {

    /** @brief Requests of one world and the contents of its scene and regions. */
    class WorldLoader {
    public:
        WorldLoader(
            const WorldContext&                context,
            ecs::World&                        entities,
            wmoge::Optional<asset::AssetIndex> scene
        ) noexcept;

        void update(u32 max_entities) noexcept;

        /** @brief Stop all background tasks. */
        void cancel_tasks() noexcept;

        /** @brief Whether a background task still uses this world. */
        [[nodiscard]] bool is_busy() const noexcept;

        [[nodiscard]] Status request(const RegionRequest& request) noexcept;
        [[nodiscard]] RegionState get_state(StringId region) const noexcept;
        [[nodiscard]] WorldStatus get_status() const noexcept;
        [[nodiscard]] StringView format_failure(StringId region, Span<char> buffer) const noexcept;

    private:
        struct LoadedRegion {
            LoadedRegion(
                StringId            region,
                const WorldContext& context,
                ecs::World&         entities,
                asset::AssetIndex   asset
            ) noexcept
                : name(region),
                  content(context, entities, asset, false) {}

            StringId    name;
            RegionState target = RegionState::Unloaded; ///< Highest request, found again in every update.
            FileContent content;
        };

        void create_regions() noexcept;
        void apply_system_requests() noexcept;
        void find_targets() noexcept;
        void update_status() noexcept;
        [[nodiscard]] LoadedRegion* find_region(StringId name) noexcept;
        [[nodiscard]] const LoadedRegion* find_region(StringId name) const noexcept;

    private:
        const WorldContext&          m_context;
        ecs::World&                  m_entities;
        wmoge::Optional<FileContent> m_scene;
        BoundedPool<LoadedRegion>    m_regions;
        Array<RegionRequest>         m_requests;
        bool                         m_has_regions = false; ///< The scene has told which regions exist.
        WorldStatus                  m_status      = WorldStatus::Loading;
    };

} // namespace wmoge::world::detail
