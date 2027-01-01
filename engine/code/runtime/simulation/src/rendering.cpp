// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "systems_internal.hpp"

#include <wmoge/core/log.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/render/render_scene.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/simulation/rendering.hpp>
#include <wmoge/world/scene_data.generated.hpp>
#include <wmoge/world/world_clock.hpp>

#include <iterator>

namespace wmoge::simulation {

    namespace {

        constinit LogCategory LOG_RENDERING{.name = "simulation"};

        constexpr Vec3 FORWARD = {0.0f, 0.0f, -1.0f};
        constexpr Vec3 UP      = {0.0f, 1.0f, 0.0f};

        /** @brief What collect_camera remembers between frames. */
        struct CameraHistory {
            static constexpr StringView NAME = "wmoge.simulation.CameraHistory";

            ecs::Entity entity;
            bool        is_missing = false; ///< Warn once until a camera is found.
        };

        /** @brief Materials of an object without the unused entries at the end. */
        struct Materials {
            explicit Materials(const MeshRenderer& renderer) noexcept {
                for (usize i = 0; i < std::size(handles); ++i) {
                    handles[i] = renderer.materials[i].handle();
                    count      = handles[i] ? static_cast<u32>(i) + 1 : count;
                }

                for (u32 i = 0; i < count; ++i) {
                    has_gaps = has_gaps || !handles[i];
                }
            }

            Handle<render::MaterialInstance> handles[std::size(MeshRenderer{}.materials)];
            u32                              count    = 0;
            bool                             has_gaps = false;
        };

        [[nodiscard]] u64 hash_assets(Handle<render::Mesh> mesh, const Materials& materials) noexcept {
            u64        hash = 0xCBF2'9CE4'8422'2325ull;
            const auto add  = [&](u64 value) {
                hash = (hash ^ value) * 0x9E37'79B9'7F4A'7C15ull;
                hash ^= hash >> 32;
            };
            add(mesh.hash());
            for (const Handle<render::MaterialInstance> handle : materials.handles) {
                add(handle.hash());
            }

            return hash;
        }

        [[nodiscard]] render::InstanceFlags get_flags(const MeshRenderer& renderer) noexcept {
            render::InstanceFlags flags;
            const auto            add = [&](bool is_set, render::InstanceFlag flag) {
                if (is_set) {
                    flags |= flag;
                }
            };
            add(renderer.visible, render::InstanceFlag::Visible);
            add(renderer.cast_shadows, render::InstanceFlag::CastShadow);
            add(renderer.receive_decals, render::InstanceFlag::ReceiveDecals);
            return flags;
        }

        void collect_removed_meshes(
            ecs::Context&                                                        context,
            ecs::Query<ecs::Removed<RenderInstance>, ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            // The writer logs its failures.
            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each_removed<RenderInstance>([&](ecs::Entity, const RenderInstance& instance) {
                if (instance.handle) {
                    static_cast<void>(writer.remove_instance(instance.handle));
                }
            });
        }

        /** @brief Move known objects. It runs before collect_meshes, which adds new ones at their placement. */
        template<typename Placement, typename... Filters>
        void collect_transforms(
            ecs::Context& context,
            ecs::Query<
                ecs::Changed<Placement>,
                ecs::Read<Placement>,
                ecs::Read<RenderInstance>,
                ecs::ReadWorld<WorldScene>,
                Filters...> query
        ) {
            render::RenderScene* const scene = query.template read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const Placement& placement, const RenderInstance& instance) {
                if (instance.handle) {
                    static_cast<void>(writer.set_transform(instance.handle, math::to_affine(placement.value)));
                }
            });
        }

        void collect_meshes(
            ecs::Context& context,
            ecs::Query<
                ecs::Changed<MeshRenderer>,
                ecs::Read<MeshRenderer>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Write<RenderInstance>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const MeshRenderer&     renderer,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           RenderInstance&         instance) {
                const Handle<render::Mesh> mesh = renderer.mesh.handle();
                const Materials            materials(renderer);
                const u64                  assets = hash_assets(mesh, materials);
                if (instance.handle && instance.assets == assets) {
                    static_cast<void>(writer.set_flags(instance.handle, get_flags(renderer)));
                    return;
                }

                if (instance.handle) {
                    static_cast<void>(writer.remove_instance(instance.handle));
                }

                instance = {};
                if (!mesh) {
                    return;
                }

                if (!materials.count || materials.has_gaps) {
                    WG_LOG_ERROR(LOG_RENDERING, "An object without a material for each slot of its mesh is not drawn");
                    return;
                }

                const auto added = writer.add_instance({
                    .mesh      = mesh,
                    .materials = {materials.handles, materials.count},
                    .transform = math::to_affine(drawn ? drawn->value : transform.value),
                    .flags     = get_flags(renderer),
                });
                if (added) {
                    instance = {.handle = added.value(), .assets = assets};
                }
            });
        }

        void collect_removed_lights(
            ecs::Context&                                                     context,
            ecs::Query<ecs::Removed<RenderLight>, ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each_removed<RenderLight>([&](ecs::Entity, const RenderLight& light) {
                if (light.handle) {
                    static_cast<void>(writer.remove_light(light.handle));
                }
            });
        }

        [[nodiscard]] render::LightDesc to_light(const Light& light, const wmoge::Transform& placement) noexcept {
            return {
                .type          = light.type == LightType::Spot ? render::LightType::Spot : render::LightType::Point,
                .position      = placement.translation,
                .direction     = math::rotate(placement.rotation, FORWARD),
                .up            = math::rotate(placement.rotation, UP),
                .color         = light.color,
                .intensity     = light.intensity,
                .range         = light.range,
                .inner_angle   = light.inner_angle,
                .outer_angle   = light.outer_angle,
                .source_radius = light.source_radius,
                .pattern       = light.pattern.handle(),
                .flags = light.cast_shadows ? render::LightFlags(render::LightFlag::CastShadow) : render::LightFlags(),
            };
        }

        void collect_lights(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<Light>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Write<RenderLight>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::DirectionalLight sun;
            render::PacketWriter&    writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const Light&            light,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           RenderLight&            sent) {
                const wmoge::Transform& placement = drawn ? drawn->value : transform.value;
                if (light.type == LightType::Directional) {
                    if (sent.handle) {
                        static_cast<void>(writer.remove_light(sent.handle));
                        sent = {};
                    }

                    if (light.intensity > sun.intensity) {
                        sun = {
                            .direction    = math::rotate(placement.rotation, FORWARD),
                            .color        = light.color,
                            .intensity    = light.intensity,
                            .casts_shadow = light.cast_shadows,
                        };
                    }

                    return;
                }

                const render::LightDesc desc = to_light(light, placement);
                if (!sent.handle) {
                    if (const auto added = writer.add_light(desc)) {
                        sent = {.handle = added.value(), .desc = desc};
                    }
                } else if (desc != sent.desc && writer.set_light(sent.handle, desc)) {
                    sent.desc = desc;
                }
            });
            scene->get_write_packet().set_sun(sun);
        }

        void collect_camera(
            ecs::Context& context,
            ecs::Query<
                ecs::ReadAny<Camera>,
                ecs::ReadAny<world::Transform>,
                ecs::ReadAny<DrawTransform>,
                ecs::ReadWorld<WorldScene>,
                ecs::ReadWorld<WorldLook>,
                ecs::ReadWorld<world::WorldTime>,
                ecs::WriteWorld<ActiveCamera>,
                ecs::WriteWorld<CameraHistory>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::FramePacket& packet = scene->get_write_packet();
            const auto&          look   = query.read_data<WorldLook>();
            packet.set_environment(look.environment);

            auto&             active    = query.write_data<ActiveCamera>();
            auto&             history   = query.write_data<CameraHistory>();
            const f64         time      = query.read_data<world::WorldTime>().time;
            const auto* const camera    = query.find<Camera>(active.entity);
            const auto* const transform = query.find<world::Transform>(active.entity);
            if (!camera || !transform) {
                // Time stands still while the scene is loaded.
                if (!history.is_missing && time > 0.0) {
                    WG_LOG_WARNING(LOG_RENDERING, "A world has no active camera and is not drawn");
                    history.is_missing = true;
                }

                history.entity = {};
                return;
            }

            const auto* const       drawn     = query.find<DrawTransform>(active.entity);
            const wmoge::Transform& placement = drawn ? drawn->value : transform->value;
            packet.set_view({
                .camera =
                    {
                        .world_from_camera =
                            math::to_affine({.translation = placement.translation, .rotation = placement.rotation}),
                        .vertical_fov  = camera->vertical_fov,
                        .near_distance = camera->near_distance,
                    },
                .time         = {.seconds = time, .delta = context.delta_time},
                .post_process = look.post_process,
                .camera_cut   = active.is_cut || history.entity != active.entity,
            });
            active.is_cut = false;
            history       = {.entity = active.entity};
        }

        void collect_debug_draw(
            ecs::Context&,
            ecs::Query<ecs::ReadWorld<WorldScene>, ecs::WriteWorld<debug_draw::DebugDraw>> query
        ) {
#if WG_ENABLE_NON_RETAIL
            if (render::RenderScene* const scene = query.read_data<WorldScene>().scene) {
                const auto& draw = query.write_data<debug_draw::DebugDraw>();
                scene->get_write_packet().set_debug_shapes(draw.get_lines(), draw.get_shapes(), draw.get_texts());
            }
#else
            static_cast<void>(query);
#endif
        }

    } // namespace

    void detail::register_rendering(ecs::Registry& registry) noexcept {
        registry.add_component<Camera>();
        registry.add_component<RenderLight>({.track_removal = true});
        registry.add_component<Light>({.companions = {ecs::component<RenderLight>()}});
        registry.add_component<RenderInstance>({.track_removal = true});
        registry.add_component<MeshRenderer>({.track_changes = true, .companions = {ecs::component<RenderInstance>()}});
        registry.add_world_data<WorldScene>();
        registry.add_world_data<ActiveCamera>();
        registry.add_world_data<CameraHistory>();
        registry.add_world_data<WorldLook>();
        registry.add("collect_removed_meshes"_sid, &collect_removed_meshes, {.parallel = ecs::Parallel::Single});
        registry.add("collect_transforms"_sid, &collect_transforms<world::Transform, ecs::Without<DrawTransform>>);
        registry.add("collect_draw_transforms"_sid, &collect_transforms<DrawTransform>);
        registry.add("collect_meshes"_sid, &collect_meshes);
        registry.add("collect_removed_lights"_sid, &collect_removed_lights, {.parallel = ecs::Parallel::Single});
        registry.add("collect_lights"_sid, &collect_lights, {.parallel = ecs::Parallel::Single});
        registry.add("collect_camera"_sid, &collect_camera, {.parallel = ecs::Parallel::Single});
        registry.add("collect_debug_draw"_sid, &collect_debug_draw, {.parallel = ecs::Parallel::Single});
    }

} // namespace wmoge::simulation
