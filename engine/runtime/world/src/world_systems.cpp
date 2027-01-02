// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/world/world_systems.hpp>

#include "region_requests_internal.hpp"

#include <wmoge/core/string_id.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/world/entity_reference.hpp>
#include <wmoge/world/light_group_names.hpp>
#include <wmoge/world/region.hpp>
#include <wmoge/world/scene_data.generated.hpp>
#include <wmoge/world/world_clock.hpp>

namespace wmoge::world {

    namespace {

        constexpr u32 MAX_DEPTH = 256; ///< Also ends the search if game code connects parents in a circle.

        /** @brief Look at all parents, so a whole tree disappears together. */
        void destroy_orphans(ecs::Context& context, ecs::Query<ecs::Read<Parent>, ecs::ReadAny<Parent>> query) {
            query.each([&](ecs::Entity entity, const Parent& parent) {
                const Parent* link = &parent;
                for (u32 depth = 0; link && depth < MAX_DEPTH; ++depth) {
                    const ecs::Entity owner = to_entity(link->entity);
                    if (owner && !context.contains(owner)) {
                        context.commands().destroy(entity);
                        return;
                    }

                    link = query.template find<Parent>(owner);
                }
            });
        }

        void apply_region_requests(
            ecs::Context&,
            ecs::Query<ecs::Receive<RegionRequest>, ecs::WriteWorld<detail::RegionRequests>> query
        ) {
            query.each([&](const RegionRequest& request) {
                detail::append(
                    query.template write_data<detail::RegionRequests>().requests,
                    request,
                    WG_ALLOC_META("region requests")
                );
            });
        }

    } // namespace

    void register_types(ecs::Registry& registry) noexcept {
        registry.add_component<Transform>({.track_changes = true});
        registry.add_component<Parent>();
        registry.add_component<Static>();
        registry.add_message<RegionActivated>();
        registry.add_message<RegionRequest>();
        registry.add_world_data<detail::RegionRequests>();
        registry.add_world_data<WorldTime>();
        registry.add_world_data<LightGroupNames>();
        registry.add("destroy_orphans"_sid, &destroy_orphans);
        registry.add("apply_region_requests"_sid, &apply_region_requests, {.parallel = ecs::Parallel::Single});
    }

} // namespace wmoge::world
