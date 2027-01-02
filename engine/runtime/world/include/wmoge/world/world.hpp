// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/world/region.hpp>
#include <wmoge/world/world_clock.hpp>

namespace wmoge::world {

    class WorldManager;

    namespace detail {

        struct WorldContext;
        class WorldLoader;

    } // namespace detail

    enum class WorldStatus : u8 {
        Loading,
        Ready,  ///< The scene and the regions marked `load: Start` have been active.
        Failed, ///< The scene or one of these regions could not be loaded.
    };

    /** @brief What a world consists of. The definition outlives the world. */
    struct WorldDesc {
        const ecs::WorldDefinition&        definition;
        wmoge::Optional<asset::AssetIndex> scene{}; ///< Asset of type Scene. Without one, the world starts empty.
        u32                                max_entities = 65'536;
    };

    /**
     * @brief Running copy of a scene with its own entities and time. Created by WorldManager.
     *
     * Use it from the main thread while none of its systems run. Systems send a RegionRequest instead.
     */
    class World {
    public:
        WG_ENGINE_API World(const detail::WorldContext& context, const WorldDesc& desc) noexcept;
        WG_ENGINE_API ~World();

        World(const World&)            = delete;
        World& operator=(const World&) = delete;

        [[nodiscard]] ecs::World& get_entities() noexcept { return m_entities; }
        [[nodiscard]] const ecs::World& get_entities() const noexcept { return m_entities; }
        [[nodiscard]] WorldClock& get_clock() noexcept { return m_clock; }
        [[nodiscard]] const WorldClock& get_clock() const noexcept { return m_clock; }
        [[nodiscard]] WG_ENGINE_API WorldStatus get_status() const noexcept;

        /**
         * @brief Ask for a region as Ready or Active, or take the request back with Unloaded.
         *
         * Each requester has one request per region, and the highest one counts. The region is unloaded when the last
         * request is gone. Requests take effect in WorldManager::update.
         *
         * @return NotFound for an unknown region. Before the scene is loaded, unknown regions are only logged.
         */
        WG_ENGINE_API Status request_region(StringId region, RegionState state, StringId requester) noexcept;

        Status release_region(StringId region, StringId requester) noexcept {
            return request_region(region, RegionState::Unloaded, requester);
        }

        /** @brief Return Unloaded for unknown regions and before the scene is loaded. */
        [[nodiscard]] WG_ENGINE_API RegionState get_region_state(StringId region) const noexcept;

        /**
         * @brief Describe why a region failed. A null name stands for the scene itself.
         * The view borrows the buffer. The text is empty if nothing failed.
         */
        [[nodiscard]] WG_ENGINE_API StringView format_failure(StringId region, Span<char> buffer) const noexcept;

    private:
        friend class WorldManager;

        ecs::World           m_entities;
        WorldClock           m_clock;
        Allocator&           m_allocator;
        detail::WorldLoader* m_loader;
    };

} // namespace wmoge::world
