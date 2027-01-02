// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "file_content_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/jobs/job_system.hpp>

#include <algorithm>
#include <utility>

namespace wmoge::world::detail {

    FileContent::FileContent(
        const WorldContext& context,
        ecs::World&         entities,
        asset::AssetIndex   asset,
        bool                is_scene
    ) noexcept
        : m_context(context),
          m_entities(entities),
          m_asset(asset),
          m_is_scene(is_scene),
          m_group(context.assets) {}

    FileContent::~FileContent() {
        WG_VERIFY(!m_is_filling, "The background work of a world has not finished");
        remove_entities();
    }

    bool FileContent::update(RegionState target, u32& entity_budget) noexcept {
        for (;;) {
            const Step step = m_step;
            switch (m_step) {
                case Step::Unloaded:
                    if (target != RegionState::Unloaded) {
                        const Status status = m_group.add(m_asset);
                        m_requested         = RegionState::Unloaded;
                        m_step              = Step::Assets;
                        if (!status) {
                            fail(status);
                        }
                    }

                    break;
                case Step::Assets:
                    if (target == RegionState::Unloaded) {
                        go_back(target);
                        break;
                    }

                    request_assets(target);
                    if (m_step == Step::Assets && m_group.get_state() == asset::AssetState::Failed) {
                        fail(m_group.get_failure());
                    } else if (m_step == Step::Assets && m_group.get_state() == asset::AssetState::Ready) {
                        begin_batch();
                    }

                    break;
                case Step::Filling:
                    if (m_is_filling) {
                        if (target == RegionState::Unloaded) {
                            cancel_task();
                        }
                    } else if (target == RegionState::Unloaded) {
                        remove_entities();
                        go_back(target);
                    } else if (!m_is_filled) {
                        submit_task(target);
                    } else if (m_status) {
                        m_step = Step::Ready;
                    } else if (m_status == StatusCode::Cancelled) {
                        // The region is needed again after its task was cancelled.
                        remove_entities();
                        go_back(target);
                    } else {
                        fail(m_status);
                    }

                    break;
                case Step::Ready:
                    if (target == RegionState::Unloaded) {
                        remove_entities();
                        go_back(target);
                    } else if (target == RegionState::Active) {
                        m_step = Step::Activating;
                    }

                    break;
                case Step::Activating:
                    if (target != RegionState::Active) {
                        remove_entities();
                        go_back(target);
                    } else {
                        const u32  before  = m_entities.get_entity_count();
                        const bool is_done = m_entities.commit(*m_batch, entity_budget);
                        entity_budget -= (std::min)(entity_budget, m_entities.get_entity_count() - before);
                        if (is_done) {
                            m_batch.reset();
                            m_step = Step::Active;
                            return true;
                        }
                    }

                    break;
                case Step::Active:
                    if (target != RegionState::Active) {
                        remove_entities();
                        go_back(target);
                    }

                    break;
                case Step::Failed:
                    if (target == RegionState::Unloaded) {
                        go_back(target);
                    }

                    break;
            }

            if (m_step == step) {
                return false;
            }
        }
    }

    void FileContent::complete(Status status) noexcept {
        m_is_filling = false;
        m_is_filled  = true;
        m_status     = status;
        m_task       = {};
    }

    void FileContent::cancel_task() noexcept {
        if (m_is_filling) {
            m_context.jobs.cancel(m_task);
        }
    }

    RegionState FileContent::get_state() const noexcept {
        switch (m_step) {
            case Step::Unloaded:
                return RegionState::Unloaded;
            case Step::Assets:
            case Step::Filling:
                return RegionState::Loading;
            case Step::Ready:
                return RegionState::Ready;
            case Step::Activating:
                return RegionState::Activating;
            case Step::Active:
                return RegionState::Active;
            case Step::Failed:
                break;
        }

        return RegionState::Failed;
    }

    const LoadedFile* FileContent::find_file() const noexcept {
        return m_is_scene ? m_context.scene_assets.find(m_context.assets.get_handle<Scene>(m_asset))
                          : m_context.scene_assets.find(m_context.assets.get_handle<Region>(m_asset));
    }

    StringView FileContent::format_failure(Span<char> buffer) const noexcept {
        if (m_step != Step::Failed) {
            return {};
        }

        const asset::AssetIndex asset = m_group.get_failed_asset();
        if (asset != asset::AssetIndex::Invalid) {
            return m_context.assets.format_failure(asset, buffer);
        }

        const auto text = try_format_to(buffer, "The content could not be created: {}", m_status);
        return text ? text.value() : StringView{};
    }

    void FileContent::run_task(jobs::JobContext& context, void* data) noexcept {
        auto& content = *static_cast<FileContent*>(data);
        for (u32 block = context.get_range().begin; block < context.get_range().end; ++block) {
            if (const Status status = content.m_batch->fill(block, content.m_asset_handles); !status) {
                context.fail(status);
                return;
            }
        }
    }

    void FileContent::request_assets(RegionState target) noexcept {
        if (m_requested < target) {
            m_requested = target;
            const Status status =
                m_group.request(target == RegionState::Active ? asset::Priority::High : asset::Priority::Normal);
            if (!status) {
                fail(status);
            }
        }
    }

    void FileContent::begin_batch() noexcept {
        const LoadedFile* const file = find_file();
        if (!file) {
            WG_LOG_ERROR(LOG_WORLD, "An asset is used as a scene or region but has another type");
            fail(StatusCode::InvalidArgument);
            return;
        }

        if (!m_is_scene) {
            m_entity_group = m_entities.create_group();
        }

        m_asset_handles = file->entities.asset_handles;
        Result<ecs::EntityBatch> batch =
            m_entities.begin_batch({.blocks = file->entities.blocks, .group = m_entity_group});
        if (!batch) {
            fail(batch.status());
            return;
        }

        m_batch.emplace(std::move(batch.value()));
        m_is_filled = false;
        m_step      = Step::Filling;
    }

    void FileContent::submit_task(RegionState target) noexcept {
        const Status status = m_context.jobs.submit(
            {
                .function  = &run_task,
                .data      = this,
                .count     = static_cast<u32>(m_batch->get_block_count()),
                .grain     = 1,
                .priority  = target == RegionState::Active ? jobs::Priority::High : jobs::Priority::Normal,
                .queue     = &m_context.completions,
                .user_data = reinterpret_cast<uptr>(this),
            },
            &m_task
        );
        if (status) {
            m_is_filling = true;
        } else if (status != StatusCode::OutOfCapacity) {
            fail(status);
        }
    }

    void FileContent::fail(Status status) noexcept {
        remove_entities();
        m_status = status;
        m_step   = Step::Failed;
    }

    void FileContent::remove_entities() noexcept {
        if (m_batch) {
            m_entities.cancel(*m_batch);
            m_batch.reset();
        }

        if (!m_entity_group.is_default()) {
            m_entities.destroy_group(m_entity_group);
            m_entity_group = {};
        }
    }

    void FileContent::go_back(RegionState target) noexcept {
        if (target == RegionState::Unloaded) {
            m_group.release();
            m_step = Step::Unloaded;
        } else {
            m_step = Step::Assets;
        }
    }

} // namespace wmoge::world::detail
