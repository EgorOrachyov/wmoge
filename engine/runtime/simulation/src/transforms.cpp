// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "systems_internal.hpp"

#include <wmoge/core/string_id.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/world/entity_reference.hpp>
#include <wmoge/world/scene_data.generated.hpp>
#include <wmoge/world/world_clock.hpp>

namespace wmoge::simulation {

    namespace {

        constexpr u32 MAX_DEPTH = 256; ///< Also ends the search if game code connects parents in a circle.

        /** @brief The entity without a parent that carries a child, and the placement of the child relative to it. */
        struct Root {
            ecs::Entity      entity; ///< Null if the parents form a circle.
            wmoge::Transform local;
        };

        template<typename Query>
        [[nodiscard]] Root find_root(const Query& query, const world::Parent& parent) noexcept {
            Root                 root{.entity = {}, .local = parent.local};
            const world::Parent* link = &parent;
            for (u32 depth = 0; depth < MAX_DEPTH; ++depth) {
                const ecs::Entity owner = world::to_entity(link->entity);
                link                    = query.template find<world::Parent>(owner);
                if (!link) {
                    root.entity = owner;
                    break;
                }

                root.local = math::combine(link->local, root.local);
            }

            return root;
        }

        /** @brief Write only differences, so objects at rest do not count as changed. */
        template<ecs::Component T>
        void set_value(const ecs::Mut<T>& component, const wmoge::Transform& value) noexcept {
            if (component->value != value) {
                component.edit().value = value;
            }
        }

        void update_transforms(
            ecs::Context&,
            ecs::Query<
                ecs::Write<world::Transform>,
                ecs::Read<world::Parent>,
                ecs::ReadAny<world::Parent>,
                ecs::ReadAny<world::Transform>> query
        ) {
            query.each([&](ecs::Mut<world::Transform> transform, const world::Parent& parent) {
                const Root root = find_root(query, parent);
                if (const auto* const carrier = query.template find<world::Transform>(root.entity)) {
                    set_value(transform, math::combine(carrier->value, root.local));
                }
            });
        }

        void store_transforms(
            ecs::Context&,
            ecs::Query<ecs::Write<DrawTransform>, ecs::Read<world::Transform>, ecs::Without<world::Parent>> query
        ) {
            query.each([](ecs::Mut<DrawTransform> drawn, const world::Transform& transform) {
                if (!drawn->is_continuous || drawn->previous != transform.value) {
                    DrawTransform& changed = drawn.edit();
                    changed.previous       = transform.value;
                    changed.is_continuous  = true;
                }
            });
        }

        void interpolate_transforms(
            ecs::Context&,
            ecs::Query<
                ecs::Write<DrawTransform>,
                ecs::Read<world::Transform>,
                ecs::Without<world::Parent>,
                ecs::ReadWorld<world::WorldTime>> query
        ) {
            const f32 fraction = query.read_data<world::WorldTime>().tick_fraction;
            query.each([&](ecs::Mut<DrawTransform> drawn, const world::Transform& transform) {
                const bool is_moving = drawn->is_continuous && drawn->previous != transform.value;
                set_value(
                    drawn,
                    is_moving ? math::interpolate(drawn->previous, transform.value, fraction) : transform.value
                );
            });
        }

        /** @brief Children of objects that do not move in ticks are drawn at their exact placement. */
        void attach_draw_transforms(
            ecs::Context&,
            ecs::Query<
                ecs::Write<DrawTransform>,
                ecs::Read<world::Transform>,
                ecs::Read<world::Parent>,
                ecs::ReadAny<world::Parent>,
                ecs::ReadAny<DrawTransform>> query
        ) {
            query.each(
                [&](ecs::Mut<DrawTransform> drawn, const world::Transform& transform, const world::Parent& parent) {
                    const Root        root    = find_root(query, parent);
                    const auto* const carrier = query.template find<DrawTransform>(root.entity);
                    set_value(drawn, carrier ? math::combine(carrier->value, root.local) : transform.value);
                }
            );
        }

    } // namespace

    void detail::register_transforms(ecs::Registry& registry) noexcept {
        registry.add_component<DrawTransform>({.track_changes = true});
        registry.add_companion<world::Parent, DrawTransform>();
        registry.add("update_transforms"_sid, &update_transforms, {.parallel = ecs::Parallel::Single});
        registry.add("store_transforms"_sid, &store_transforms);
        registry.add("interpolate_transforms"_sid, &interpolate_transforms);
        registry.add("attach_draw_transforms"_sid, &attach_draw_transforms, {.parallel = ecs::Parallel::Single});
    }

} // namespace wmoge::simulation
