// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "systems_internal.hpp"

#include <wmoge/core/string_id.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/simulation/components.generated.hpp>

namespace wmoge::simulation {

    namespace {

        void expire_lifetimes(ecs::Context& context, ecs::Query<ecs::Write<Lifetime>> query) {
            query.each([&](ecs::Entity entity, Lifetime& lifetime) {
                lifetime.remaining -= context.delta_time;
                if (lifetime.remaining <= 0.0f) {
                    context.commands().destroy(entity);
                }
            });
        }

    } // namespace

    void detail::register_lifetimes(ecs::Registry& registry) noexcept {
        registry.add_component<Lifetime>();
        registry.add("expire_lifetimes"_sid, &expire_lifetimes);
    }

} // namespace wmoge::simulation
