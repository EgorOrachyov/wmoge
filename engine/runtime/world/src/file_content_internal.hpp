// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_group.hpp>
#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/ecs/entity_batch.hpp>
#include <wmoge/jobs/task.hpp>
#include <wmoge/world/region.hpp>
#include <wmoge/world/scene_assets.hpp>
#include <wmoge/world/world_manager.hpp>

namespace wmoge::jobs {

    class JobSystem;

} // namespace wmoge::jobs

namespace wmoge::ecs {

    class World;

} // namespace wmoge::ecs

namespace wmoge::world::detail {

    /**
     * @brief Loads the entities of a scene or region step by step and removes them again.
     * The address is stable, because background tasks fill the entity batch of this object.
     */
    class FileContent {
    public:
        /** @param is_scene The entities belong to the default group and stay as long as the world. */
        FileContent(const WorldContext& context, ecs::World& entities, asset::AssetIndex asset, bool is_scene) noexcept;
        ~FileContent();

        FileContent(const FileContent&)            = delete;
        FileContent& operator=(const FileContent&) = delete;

        /**
         * @brief Move towards Unloaded, Ready or Active as far as possible without waiting.
         * @param entity_budget Number of entities that may still be added in this frame.
         * @return Whether the last entity was added now.
         */
        bool update(RegionState target, u32& entity_budget) noexcept;

        /** @brief Accept the result of the background task. */
        void complete(Status status) noexcept;

        /** @brief Stop the background task, whose result still arrives. */
        void cancel_task() noexcept;

        [[nodiscard]] bool is_filling() const noexcept { return m_is_filling; }
        [[nodiscard]] RegionState get_state() const noexcept;

        /** @brief Return the loaded file, or null. */
        [[nodiscard]] const LoadedFile* find_file() const noexcept;

        [[nodiscard]] StringView format_failure(Span<char> buffer) const noexcept;

    private:
        enum class Step : u8 {
            Unloaded,
            Assets,  ///< Waits for the asset group.
            Filling, ///< Waits for a free task and its result.
            Ready,
            Activating,
            Active,
            Failed,
        };

        static void run_task(jobs::JobContext& context, void* data) noexcept;

        void request_assets(RegionState target) noexcept;
        void begin_batch() noexcept;
        void submit_task(RegionState target) noexcept;
        void fail(Status status) noexcept;

        /** @brief Remove all entities, prepared ones as well. */
        void remove_entities() noexcept;

        /** @brief Return to an earlier step after the entities were removed. */
        void go_back(RegionState target) noexcept;

    private:
        const WorldContext&               m_context;
        ecs::World&                       m_entities;
        asset::AssetIndex                 m_asset;
        bool                              m_is_scene;
        bool                              m_is_filling = false;
        bool                              m_is_filled  = false;
        Step                              m_step       = Step::Unloaded;
        RegionState                       m_requested  = RegionState::Unloaded; ///< Decides the priority.
        asset::AssetGroup                 m_group;
        ecs::EntityGroup                  m_entity_group;
        wmoge::Optional<ecs::EntityBatch> m_batch;
        Span<const u64>                   m_asset_handles;
        jobs::TaskHandle                  m_task;
        Status                            m_status; ///< Result of the task, or cause of the failure.
    };

} // namespace wmoge::world::detail
