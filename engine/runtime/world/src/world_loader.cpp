// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "world_loader_internal.hpp"

#include "log_internal.hpp"
#include "region_requests_internal.hpp"

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/world/light_group_names.hpp>

#include <algorithm>

namespace wmoge::world::detail {

    WorldLoader::WorldLoader(
        const WorldContext&                context,
        ecs::World&                        entities,
        wmoge::Optional<asset::AssetIndex> scene
    ) noexcept
        : m_context(context),
          m_entities(entities),
          m_regions(context.allocator),
          m_requests(context.allocator) {
        if (scene) {
            m_scene.emplace(context, entities, *scene, true);
        } else {
            m_has_regions = true;
            m_status      = WorldStatus::Ready;
        }
    }

    void WorldLoader::update(u32 max_entities) noexcept {
        WG_PROFILE_SCOPE("world update regions");
        m_entities.sync();
        apply_system_requests();
        if (!m_scene) {
            return;
        }

        u32 budget = max_entities;
        m_scene->update(RegionState::Active, budget);
        if (!m_has_regions && m_scene->find_file()) {
            create_regions();
        }

        find_targets();
        m_regions.for_each([&](Handle<LoadedRegion>, LoadedRegion& region) {
            if (region.content.update(region.target, budget)) {
                m_entities.send_to_world(RegionActivated{region.name});
            }
        });
        update_status();
    }

    void WorldLoader::cancel_tasks() noexcept {
        if (m_scene) {
            m_scene->cancel_task();
        }

        m_regions.for_each([](Handle<LoadedRegion>, LoadedRegion& region) { region.content.cancel_task(); });
    }

    bool WorldLoader::is_busy() const noexcept {
        bool is_busy = m_scene && m_scene->is_filling();
        m_regions.for_each([&](Handle<LoadedRegion>, const LoadedRegion& region) {
            is_busy = is_busy || region.content.is_filling();
        });
        return is_busy;
    }

    Status WorldLoader::request(const RegionRequest& request) noexcept {
        const RegionState state = request.state;
        if (state != RegionState::Unloaded && state != RegionState::Ready && state != RegionState::Active) {
            return StatusCode::InvalidArgument;
        }

        if (m_has_regions && !find_region(request.region)) {
            WG_LOG_ERROR(LOG_WORLD, "The scene has no region {}", request.region);
            return StatusCode::NotFound;
        }

        RegionRequest* const it = std::ranges::find_if(m_requests, [&](const RegionRequest& other) {
            return other.region == request.region && other.requester == request.requester;
        });
        if (it != m_requests.end()) {
            if (state == RegionState::Unloaded) {
                m_requests.remove_swap(static_cast<usize>(it - m_requests.begin()));
            } else {
                it->state = state;
            }
        } else if (state != RegionState::Unloaded) {
            append(m_requests, request, WG_ALLOC_META("region requests"));
        }

        return {};
    }

    RegionState WorldLoader::get_state(StringId region) const noexcept {
        const LoadedRegion* const found = find_region(region);
        return found ? found->content.get_state() : RegionState::Unloaded;
    }

    WorldStatus WorldLoader::get_status() const noexcept {
        return m_status;
    }

    StringView WorldLoader::format_failure(StringId region, Span<char> buffer) const noexcept {
        if (!region) {
            return m_scene ? m_scene->format_failure(buffer) : StringView{};
        }

        const LoadedRegion* const found = find_region(region);
        return found ? found->content.format_failure(buffer) : StringView{};
    }

    void WorldLoader::create_regions() noexcept {
        m_has_regions     = true;
        const auto& scene = *static_cast<const SceneDesc*>(m_scene->find_file()->description);
        if (scene.regions.count) {
            m_regions.reserve(scene.regions.count, WG_ALLOC_META("world regions"));
        }

        auto& names = m_entities.get_data<LightGroupNames>();
        names.groups.clear();
        for (const schema::CookedString& name : scene.light_groups) {
            const Span<const char> text = name.view();
            names.add(StringView(text.data(), text.size()));
        }

        for (const SceneRegion& entry : scene.regions) {
            const asset::AssetIndex asset = m_context.assets.find(entry.region.handle());
            static_cast<void>(m_regions.emplace(entry.name, m_context, m_entities, asset));
            if (entry.load_at_start) {
                static_cast<void>(request({entry.name, START_REQUEST, RegionState::Active}));
            }
        }

        for (usize i = m_requests.size(); i-- > 0;) {
            if (!find_region(m_requests[i].region)) {
                WG_LOG_ERROR(LOG_WORLD, "The scene has no region {}", m_requests[i].region);
                m_requests.remove_swap(i);
            }
        }
    }

    void WorldLoader::apply_system_requests() noexcept {
        Array<RegionRequest>& requests = m_entities.get_data<RegionRequests>().requests;
        for (const RegionRequest& entry : requests) {
            if (!request(entry)) {
                WG_LOG_ERROR(LOG_WORLD, "A system sent a request for the region {} that is ignored", entry.region);
            }
        }

        requests.clear();
    }

    void WorldLoader::find_targets() noexcept {
        m_regions.for_each([](Handle<LoadedRegion>, LoadedRegion& region) { region.target = RegionState::Unloaded; });
        for (const RegionRequest& entry : m_requests) {
            if (LoadedRegion* const region = find_region(entry.region)) {
                region->target = (std::max)(region->target, entry.state);
            }
        }
    }

    void WorldLoader::update_status() noexcept {
        if (m_status != WorldStatus::Loading) {
            return;
        }

        // Requests of the scene that the game has taken back no longer matter.
        WorldStatus status = m_scene->get_state() == RegionState::Active ? WorldStatus::Ready : WorldStatus::Loading;
        bool        failed = m_scene->get_state() == RegionState::Failed;
        for (const RegionRequest& entry : m_requests) {
            if (entry.requester == START_REQUEST) {
                const RegionState state = get_state(entry.region);
                failed                  = failed || state == RegionState::Failed;
                status                  = state == RegionState::Active ? status : WorldStatus::Loading;
            }
        }

        m_status = failed ? WorldStatus::Failed : status;
    }

    WorldLoader::LoadedRegion* WorldLoader::find_region(StringId name) noexcept {
        return const_cast<LoadedRegion*>(static_cast<const WorldLoader*>(this)->find_region(name));
    }

    const WorldLoader::LoadedRegion* WorldLoader::find_region(StringId name) const noexcept {
        const LoadedRegion* found = nullptr;
        m_regions.for_each([&](Handle<LoadedRegion>, const LoadedRegion& region) {
            if (region.name == name) {
                found = &region;
            }
        });
        return found;
    }

} // namespace wmoge::world::detail
