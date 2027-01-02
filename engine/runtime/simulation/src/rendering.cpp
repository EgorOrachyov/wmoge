// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "systems_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/render/render_scene.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/simulation/rendering.hpp>
#include <wmoge/world/entity_reference.hpp>
#include <wmoge/world/light_group_names.hpp>
#include <wmoge/world/scene_data.generated.hpp>
#include <wmoge/world/world_clock.hpp>

#include <iterator>
#include <tuple>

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
            StringId    unknown_light_group;
        };

        /** @brief Changes that did not fit into the packets of earlier frames. */
        struct LostChanges {
            static constexpr StringView NAME = "wmoge.simulation.LostChanges";

            template<typename... Handles>
            using Lists = std::tuple<Array<Handles>...>;

            explicit LostChanges(Allocator& allocator) noexcept
                : removed(
                      Array<render::InstanceHandle>(allocator),
                      Array<render::LightHandle>(allocator),
                      Array<render::DecalHandle>(allocator),
                      Array<render::FakeLightHandle>(allocator),
                      Array<render::FlareHandle>(allocator),
                      Array<render::ProbeVolumeHandle>(allocator),
                      Array<render::ReflectionProbeHandle>(allocator),
                      Array<render::FogVolumeHandle>(allocator)
                  ) {}

            Lists<
                render::InstanceHandle,
                render::LightHandle,
                render::DecalHandle,
                render::FakeLightHandle,
                render::FlareHandle,
                render::ProbeVolumeHandle,
                render::ReflectionProbeHandle,
                render::FogVolumeHandle>
                 removed;               ///< Objects whose entity no longer exists.
            bool has_instances = false; ///< Some RenderInstance is marked.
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

        /** @brief Return the number of a light group, or zero with one warning for each unknown name of an object. */
        [[nodiscard]] u8
        find_light_group(const world::LightGroupNames& names, StringId name, StringId& unknown_name) noexcept {
            const u8 group = name ? names.find(name) : u8{0};
            if (!group && name != unknown_name) {
                unknown_name = name;
                if (name) {
                    WG_LOG_WARNING(LOG_RENDERING, "The scene has no light group {}", name);
                }
            }

            return group;
        }

        /** @brief Return a number for everything that only a new instance can change. */
        [[nodiscard]] u64 hash_assets(Handle<render::Mesh> mesh, const Materials& materials, u8 light_group) noexcept {
            u64        hash = 0xCBF2'9CE4'8422'2325ull;
            const auto add  = [&](u64 value) {
                hash = (hash ^ value) * 0x9E37'79B9'7F4A'7C15ull;
                hash ^= hash >> 32;
            };
            add(mesh.hash());
            add(light_group);
            for (const Handle<render::MaterialInstance> handle : materials.handles) {
                add(handle.hash());
            }

            return hash;
        }

        [[nodiscard]] render::InstanceFlags get_flags(const MeshRenderer& renderer, bool is_static) noexcept {
            render::InstanceFlags flags;
            const auto            add = [&](bool is_set, render::InstanceFlag flag) {
                if (is_set) {
                    flags |= flag;
                }
            };
            add(renderer.visible, render::InstanceFlag::Visible);
            add(renderer.cast_shadows, render::InstanceFlag::CastShadow);
            add(renderer.receive_decals, render::InstanceFlag::ReceiveDecals);
            add(is_static, render::InstanceFlag::Static);
            return flags;
        }

        /** @brief Move known objects. It runs before collect_meshes, which adds new ones at their placement. */
        template<typename Placement, typename... Filters>
        void collect_transforms(
            ecs::Context& context,
            ecs::Query<
                ecs::Changed<Placement>,
                ecs::Read<Placement>,
                ecs::Write<RenderInstance>,
                ecs::ReadWorld<WorldScene>,
                Filters...> query
        ) {
            render::RenderScene* const scene = query.template read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const Placement& placement, RenderInstance& instance) {
                if (instance.handle) {
                    instance.has_lost_transform =
                        !writer.set_transform(instance.handle, math::to_affine(placement.value));
                }
            });
        }

        /** @brief Bring an object up to date, or mark it if the packet is full. */
        void send_instance(
            render::PacketWriter&         writer,
            const world::LightGroupNames& groups,
            const MeshRenderer&           renderer,
            const wmoge::Transform&       placement,
            bool                          is_static,
            RenderInstance&               instance
        ) noexcept {
            const Handle<render::Mesh> mesh = renderer.mesh.handle();
            const Materials            materials(renderer);
            const u8  group  = find_light_group(groups, renderer.light_group, instance.unknown_light_group);
            const u64 assets = hash_assets(mesh, materials, group);
            if (instance.handle && instance.assets == assets) {
                instance.has_lost_renderer = !writer.set_flags(instance.handle, get_flags(renderer, is_static));
                return;
            }

            if (instance.handle && !writer.remove_instance(instance.handle)) {
                instance.has_lost_renderer = true;
                return;
            }

            instance = {.unknown_light_group = instance.unknown_light_group};
            if (!mesh) {
                return;
            }

            if (!materials.count || materials.has_gaps) {
                WG_LOG_ERROR(LOG_RENDERING, "An object without a material for each slot of its mesh is not drawn");
                return;
            }

            const auto added = writer.add_instance({
                .mesh        = mesh,
                .materials   = {materials.handles, materials.count},
                .transform   = math::to_affine(placement),
                .light_group = group,
                .flags       = get_flags(renderer, is_static),
            });
            if (added) {
                instance.handle = added.value();
                instance.assets = assets;
            } else {
                instance.has_lost_renderer = true;
            }
        }

        void collect_meshes(
            ecs::Context& context,
            ecs::Query<
                ecs::Changed<MeshRenderer>,
                ecs::Read<MeshRenderer>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Optional<ecs::Read<world::Static>>,
                ecs::Write<RenderInstance>,
                ecs::ReadWorld<world::LightGroupNames>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            const auto&           groups = query.read_data<world::LightGroupNames>();
            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const MeshRenderer&     renderer,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           const world::Static*    fixed,
                           RenderInstance&         instance) {
                const wmoge::Transform& placement = drawn ? drawn->value : transform.value;
                send_instance(writer, groups, renderer, placement, fixed != nullptr, instance);
            });
        }

        /** @brief Send the changes of objects again that did not fit into earlier packets. Usually there are none. */
        void collect_lost_changes(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<MeshRenderer>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Optional<ecs::Read<world::Static>>,
                ecs::Write<RenderInstance>,
                ecs::ReadWorld<world::LightGroupNames>,
                ecs::ReadWorld<WorldScene>,
                ecs::WriteWorld<LostChanges>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            // What this packet has lost belongs into a later one.
            auto&      lost    = query.write_data<LostChanges>();
            const bool is_full = scene->get_write_packet().is_full();
            if (is_full || !lost.has_instances) {
                lost.has_instances = lost.has_instances || is_full;
                return;
            }

            const auto&           groups   = query.read_data<world::LightGroupNames>();
            bool                  has_more = false;
            render::PacketWriter& writer   = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const MeshRenderer&     renderer,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           const world::Static*    fixed,
                           RenderInstance&         instance) {
                const wmoge::Transform& placement = drawn ? drawn->value : transform.value;
                if (instance.has_lost_renderer) {
                    send_instance(writer, groups, renderer, placement, fixed != nullptr, instance);
                }

                if (instance.has_lost_transform) {
                    instance.has_lost_transform = !writer.set_transform(instance.handle, math::to_affine(placement));
                }

                has_more = has_more || instance.has_lost_renderer || instance.has_lost_transform;
            });
            lost.has_instances = has_more && scene->get_write_packet().is_full();
        }

        /** @brief Functions of the packet writer for one kind of object that is always replaced as a whole. */
        template<typename Handle, typename Desc>
        struct ObjectCalls {
            Result<Handle> (render::PacketWriter::*add)(const Desc&) noexcept;
            Status (render::PacketWriter::*set)(Handle, const Desc&) noexcept;
            Status (render::PacketWriter::*remove)(Handle) noexcept;
        };

        constexpr ObjectCalls<render::LightHandle, render::LightDesc> LIGHT_CALLS{
            .add    = &render::PacketWriter::add_light,
            .set    = &render::PacketWriter::set_light,
            .remove = &render::PacketWriter::remove_light,
        };
        constexpr ObjectCalls<render::DecalHandle, render::DecalInstanceDesc> DECAL_CALLS{
            .add    = &render::PacketWriter::add_decal,
            .set    = &render::PacketWriter::set_decal,
            .remove = &render::PacketWriter::remove_decal,
        };
        constexpr ObjectCalls<render::FakeLightHandle, render::FakeLightDesc> FAKE_LIGHT_CALLS{
            .add    = &render::PacketWriter::add_fake_light,
            .set    = &render::PacketWriter::set_fake_light,
            .remove = &render::PacketWriter::remove_fake_light,
        };
        constexpr ObjectCalls<render::FlareHandle, render::FlareDesc> FLARE_CALLS{
            .add    = &render::PacketWriter::add_flare,
            .set    = &render::PacketWriter::set_flare,
            .remove = &render::PacketWriter::remove_flare,
        };

        constexpr ObjectCalls<render::ProbeVolumeHandle, render::ProbeVolumeDesc> PROBE_VOLUME_CALLS{
            .add    = &render::PacketWriter::add_probe_volume,
            .set    = &render::PacketWriter::set_probe_volume,
            .remove = &render::PacketWriter::remove_probe_volume,
        };
        constexpr ObjectCalls<render::ReflectionProbeHandle, render::ReflectionProbeDesc> REFLECTION_PROBE_CALLS{
            .add    = &render::PacketWriter::add_reflection_probe,
            .set    = &render::PacketWriter::set_reflection_probe,
            .remove = &render::PacketWriter::remove_reflection_probe,
        };
        constexpr ObjectCalls<render::FogVolumeHandle, render::FogVolumeDesc> FOG_VOLUME_CALLS{
            .add    = &render::PacketWriter::add_fog_volume,
            .set    = &render::PacketWriter::set_fog_volume,
            .remove = &render::PacketWriter::remove_fog_volume,
        };

        /** @brief Send the values of an object if they differ from the last ones. The writer logs its failures. */
        template<typename Companion, typename Calls, typename Desc>
        void send_object(render::PacketWriter& writer, const Calls& calls, Companion& sent, const Desc& desc) noexcept {
            if (!sent.handle) {
                if (const auto added = (writer.*calls.add)(desc)) {
                    sent.handle = added.value();
                    sent.desc   = desc;
                }
            } else if (desc != sent.desc && (writer.*calls.set)(sent.handle, desc)) {
                sent.desc = desc;
            }
        }

        template<typename Companion, typename Calls>
        void remove_object(render::PacketWriter& writer, const Calls& calls, Companion& sent) noexcept {
            if (sent.handle && (writer.*calls.remove)(sent.handle)) {
                sent.handle = {};
            }
        }

        /** @brief Remove the objects of entities that no longer exist, also those that did not fit into a packet. */
        void collect_removed_objects(
            ecs::Context& context,
            ecs::Query<
                ecs::Removed<RenderInstance>,
                ecs::Removed<RenderLight>,
                ecs::Removed<RenderDecal>,
                ecs::Removed<RenderFakeLight>,
                ecs::Removed<RenderFlare>,
                ecs::Removed<RenderProbeVolume>,
                ecs::Removed<RenderReflectionProbe>,
                ecs::Removed<RenderFogVolume>,
                ecs::ReadWorld<WorldScene>,
                ecs::WriteWorld<LostChanges>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer  = scene->get_write_packet().get_writer(context.get_worker_index());
            const auto            collect = [&]<typename Companion>(ecs::Removed<Companion>, auto remove) {
                auto& lost = std::get<Array<decltype(Companion::handle)>>(query.write_data<LostChanges>().removed);
                while (!lost.empty() && (writer.*remove)(lost.back())) {
                    lost.pop_back();
                }

                query.template each_removed<Companion>([&](ecs::Entity, const Companion& object) {
                    if (object.handle && !(writer.*remove)(object.handle)) {
                        if (lost.size() == lost.capacity()) {
                            lost.reserve(std::max<usize>(lost.capacity() * 2, 64), WG_ALLOC_META("lost changes"));
                        }

                        lost.push_back(object.handle);
                    }
                });
            };
            collect(ecs::Removed<RenderInstance>(), &render::PacketWriter::remove_instance);
            collect(ecs::Removed<RenderLight>(), &render::PacketWriter::remove_light);
            collect(ecs::Removed<RenderDecal>(), &render::PacketWriter::remove_decal);
            collect(ecs::Removed<RenderFakeLight>(), &render::PacketWriter::remove_fake_light);
            collect(ecs::Removed<RenderFlare>(), &render::PacketWriter::remove_flare);
            collect(ecs::Removed<RenderProbeVolume>(), &render::PacketWriter::remove_probe_volume);
            collect(ecs::Removed<RenderReflectionProbe>(), &render::PacketWriter::remove_reflection_probe);
            collect(ecs::Removed<RenderFogVolume>(), &render::PacketWriter::remove_fog_volume);
        }

        [[nodiscard]] render::LightDesc
        to_light(const Light& light, const wmoge::Transform& placement, u8 light_group) noexcept {
            render::LightFlags flags;
            flags |= light.cast_shadows ? render::LightFlags(render::LightFlag::CastShadow) : render::LightFlags();
            flags |= light.fast_in_fog ? render::LightFlags(render::LightFlag::FastInFog) : render::LightFlags();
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
                .fog_intensity = light.fog_intensity,
                .light_group   = light_group,
                .flags         = flags,
            };
        }

        /** @brief Multiply a color by the light of a group. */
        [[nodiscard]] Color get_factor(const LightGroupLook& look, const Color& color = {1.0f, 1.0f, 1.0f}) noexcept {
            return {
                color.r * look.color.r * look.brightness,
                color.g * look.color.g * look.brightness,
                color.b * look.color.b * look.brightness,
            };
        }

        /** @brief Return the factors of all groups by number. Warn once about a name that the scene does not list. */
        [[nodiscard]] render::LightGroups
        to_light_groups(const WorldLook& look, const world::LightGroupNames& names, StringId& unknown_name) noexcept {
            render::LightGroups result;
            if (names.groups.empty()) {
                return result; // Not loaded yet, or without any groups.
            }

            for (const LightGroupLook& group : look.light_groups) {
                if (const u8 number = names.find(group.group)) {
                    result.colors[number] = get_factor(group);
                } else if (!unknown_name) {
                    unknown_name = group.group;
                    WG_LOG_WARNING(LOG_RENDERING, "The scene has no light group {} to change", group.group);
                }
            }

            return result;
        }

        void collect_lights(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<Light>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Write<RenderLight>,
                ecs::ReadWorld<world::LightGroupNames>,
                ecs::ReadWorld<WorldLook>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            const auto&              groups = query.read_data<world::LightGroupNames>();
            render::DirectionalLight sun;
            StringId                 sun_group;
            render::PacketWriter&    writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const Light&            light,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           RenderLight&            sent) {
                // Probes contain all of its light.
                if (light.bake == LightBake::Full) {
                    remove_object(writer, LIGHT_CALLS, sent);
                    return;
                }

                const wmoge::Transform& placement = drawn ? drawn->value : transform.value;
                const u8                group = find_light_group(groups, light.light_group, sent.unknown_light_group);
                if (light.type == LightType::Directional) {
                    remove_object(writer, LIGHT_CALLS, sent);
                    if (light.intensity > sun.intensity) {
                        sun = {
                            .direction    = math::rotate(placement.rotation, FORWARD),
                            .color        = light.color,
                            .intensity    = light.intensity,
                            .casts_shadow = light.cast_shadows,
                        };
                        sun_group = group ? light.light_group : StringId();
                    }

                    return;
                }

                send_object(writer, LIGHT_CALLS, sent, to_light(light, placement, group));
            });
            if (sun_group) {
                sun.color = get_factor(query.read_data<WorldLook>().get_light_group(sun_group), sun.color);
            }

            scene->get_write_packet().set_sun(sun);
        }

        /**
         * @brief Return the place of a decal on its target. It stays the same while the target moves, and changes only
         * if the decal itself is moved. Both use their simulated position, because the target can be drawn elsewhere.
         */
        template<typename Query>
        [[nodiscard]] const Affine3&
        place_on_target(RenderDecal& sent, ecs::Entity target, const Affine3& placement, const Query& query) noexcept {
            if (sent.target != target || sent.placement != placement) {
                const auto* const transform = query.template find<world::Transform>(target);
                const auto inverse = math::try_inverse(transform ? math::to_affine(transform->value) : Affine3());
                sent.target        = target;
                sent.placement     = placement;
                sent.on_target     = inverse ? *inverse * placement : placement;
            }

            return sent.on_target;
        }

        void collect_decals(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<Decal>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Write<RenderDecal>,
                ecs::ReadAny<RenderInstance>,
                ecs::ReadAny<world::Transform>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const Decal&            decal,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           RenderDecal&            sent) {
                const ecs::Entity      target_entity = world::to_entity(decal.target);
                render::InstanceHandle target;
                if (target_entity) {
                    const auto* const instance = query.find<RenderInstance>(target_entity);
                    target                     = instance ? instance->handle : target;
                }

                // Without its target, the decal would appear on everything else.
                if (!decal.decal.handle() || (target_entity && !target)) {
                    remove_object(writer, DECAL_CALLS, sent);
                    return;
                }

                Affine3 placement = math::to_affine(drawn && !target ? drawn->value : transform.value);
                if (target) {
                    placement = place_on_target(sent, target_entity, placement, query);
                }

                const render::DecalInstanceDesc desc{
                    .decal      = decal.decal.handle(),
                    .transform  = placement,
                    .opacity    = decal.opacity,
                    .fade_angle = decal.fade_angle,
                    .priority   = decal.priority,
                    .target     = target,
                };
                send_object(writer, DECAL_CALLS, sent, desc);
            });
        }

        void collect_fake_lights(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<FakeLight>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Write<RenderFakeLight>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const FakeLight&        light,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           RenderFakeLight&        sent) {
                const wmoge::Transform&     placement = drawn ? drawn->value : transform.value;
                const render::FakeLightDesc desc{
                    .type      = light.type == FakeLightType::Spot ? render::LightType::Spot : render::LightType::Point,
                    .position  = placement.translation,
                    .direction = math::rotate(placement.rotation, FORWARD),
                    .up        = math::rotate(placement.rotation, UP),
                    .color     = light.color,
                    .intensity = light.intensity,
                    .range     = light.range,
                    .outer_angle = light.outer_angle,
                    .pattern     = light.pattern.handle(),
                };
                send_object(writer, FAKE_LIGHT_CALLS, sent, desc);
            });
        }

        void collect_flares(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<Flare>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Write<RenderFlare>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const Flare&            flare,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           RenderFlare&            sent) {
                if (!flare.flare.handle()) {
                    remove_object(writer, FLARE_CALLS, sent);
                    return;
                }

                const wmoge::Transform& placement = drawn ? drawn->value : transform.value;
                const render::FlareDesc desc{
                    .flare      = flare.flare.handle(),
                    .position   = placement.translation,
                    .direction  = math::rotate(placement.rotation, FORWARD),
                    .color      = flare.color,
                    .intensity  = flare.intensity,
                    .cone_angle = flare.cone_angle,
                };
                send_object(writer, FLARE_CALLS, sent, desc);
            });
        }

        /** @brief Return the box of a probe. Like in baking, the scale of the entity has no effect. */
        [[nodiscard]] Affine3 get_probe_box(const world::Transform& transform, const Vec3& size) noexcept {
            return math::to_affine({
                .translation = transform.value.translation,
                .rotation    = transform.value.rotation,
                .scale       = size,
            });
        }

        void collect_probe_volumes(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<ProbeVolume>,
                ecs::Read<world::Transform>,
                ecs::Write<RenderProbeVolume>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const ProbeVolume& volume, const world::Transform& transform, RenderProbeVolume& sent) {
                if (!volume.probes.handle()) {
                    remove_object(writer, PROBE_VOLUME_CALLS, sent);
                    return;
                }

                const render::ProbeVolumeDesc desc{
                    .probes         = volume.probes.handle(),
                    .transform      = get_probe_box(transform, volume.size),
                    .priority       = volume.priority,
                    .blend_distance = volume.blend_distance,
                };
                send_object(writer, PROBE_VOLUME_CALLS, sent, desc);
            });
        }

        void collect_reflection_probes(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<ReflectionProbe>,
                ecs::Read<world::Transform>,
                ecs::Write<RenderReflectionProbe>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each(
                [&](const ReflectionProbe& probe, const world::Transform& transform, RenderReflectionProbe& sent) {
                    if (!probe.cubemap.handle()) {
                        remove_object(writer, REFLECTION_PROBE_CALLS, sent);
                        return;
                    }

                    const render::ReflectionProbeDesc desc{
                        .cubemap        = probe.cubemap.handle(),
                        .transform      = get_probe_box(transform, probe.size),
                        .blend_distance = probe.blend_distance,
                        .priority       = probe.priority,
                    };
                    send_object(writer, REFLECTION_PROBE_CALLS, sent, desc);
                }
            );
        }

        void collect_fog_volumes(
            ecs::Context& context,
            ecs::Query<
                ecs::Read<FogVolume>,
                ecs::Read<world::Transform>,
                ecs::Optional<ecs::Read<DrawTransform>>,
                ecs::Write<RenderFogVolume>,
                ecs::ReadWorld<WorldScene>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::PacketWriter& writer = scene->get_write_packet().get_writer(context.get_worker_index());
            query.each([&](const FogVolume&        volume,
                           const world::Transform& transform,
                           const DrawTransform*    drawn,
                           RenderFogVolume&        sent) {
                wmoge::Transform box = drawn ? drawn->value : transform.value;
                box.scale            = box.scale * volume.size;
                const render::FogVolumeDesc desc{
                    .shape          = static_cast<render::FogShape>(volume.shape),
                    .blend          = static_cast<render::FogBlend>(volume.blend),
                    .transform      = math::to_affine(box),
                    .density        = volume.density,
                    .edge_falloff   = volume.edge_falloff,
                    .albedo         = volume.albedo,
                    .emission       = volume.emission,
                    .anisotropy     = volume.anisotropy,
                    .noise_scale    = volume.noise_scale,
                    .noise_amount   = volume.noise_amount,
                    .noise_velocity = volume.noise_velocity,
                };
                send_object(writer, FOG_VOLUME_CALLS, sent, desc);
            });
        }

        void send_screen_effects(render::FramePacket& packet, const ScreenEffects& effects) noexcept {
            FixedArray<render::ActiveScreenEffect, ScreenEffects::MAX_EFFECTS> active;
            for (const ScreenEffects::Effect& effect : effects.effects) {
                if (effect.effect && effect.strength > 0.0f) {
                    active.push_back({
                        .effect     = effect.effect,
                        .parameters = effect.parameters,
                        .strength   = effect.strength,
                        .priority   = effect.priority,
                    });
                }
            }

            // The packet logs its failures.
            static_cast<void>(packet.set_screen_effects(active));
        }

        void collect_camera(
            ecs::Context& context,
            ecs::Query<
                ecs::ReadAny<Camera>,
                ecs::ReadAny<world::Transform>,
                ecs::ReadAny<DrawTransform>,
                ecs::ReadWorld<WorldScene>,
                ecs::ReadWorld<WorldLook>,
                ecs::ReadWorld<world::LightGroupNames>,
                ecs::ReadWorld<CameraLook>,
                ecs::ReadWorld<ScreenEffects>,
                ecs::ReadWorld<world::WorldTime>,
                ecs::WriteWorld<ActiveCamera>,
                ecs::WriteWorld<CameraHistory>> query
        ) {
            render::RenderScene* const scene = query.read_data<WorldScene>().scene;
            if (!scene) {
                return;
            }

            render::FramePacket& packet = scene->get_write_packet();
            packet.set_environment(query.read_data<WorldLook>().environment);

            auto& active  = query.write_data<ActiveCamera>();
            auto& history = query.write_data<CameraHistory>();
            packet.set_light_groups(to_light_groups(
                query.read_data<WorldLook>(),
                query.read_data<world::LightGroupNames>(),
                history.unknown_light_group
            ));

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
            const auto&             look      = query.read_data<CameraLook>();
            packet.set_view({
                .camera =
                    {
                        .world_from_camera =
                            math::to_affine({.translation = placement.translation, .rotation = placement.rotation}),
                        .vertical_fov  = camera->vertical_fov,
                        .near_distance = camera->near_distance,
                    },
                .time              = {.seconds = time, .delta = context.delta_time},
                .post_process      = look.post_process,
                .color_table_blend = look.color_table_blend,
                .camera_cut        = active.is_cut || history.entity != active.entity,
            });
            active.is_cut      = false;
            history.entity     = active.entity;
            history.is_missing = false;
            send_screen_effects(packet, query.read_data<ScreenEffects>());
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

    void WorldLook::set_light_group(StringId group, const Color& color, f32 brightness) noexcept {
        WG_VERIFY(group && brightness >= 0.0f, "A light group needs a name and no negative brightness");
        const LightGroupLook look{.group = group, .color = color, .brightness = brightness};
        for (LightGroupLook& other : light_groups) {
            if (other.group == group) {
                other = look;
                return;
            }
        }

        if (light_groups.size() == light_groups.capacity()) {
            WG_LOG_ERROR(LOG_RENDERING, "The light group {} is ignored, because a scene has at most 6", group);
            return;
        }

        light_groups.push_back(look);
    }

    LightGroupLook WorldLook::get_light_group(StringId group) const noexcept {
        for (const LightGroupLook& look : light_groups) {
            if (look.group == group) {
                return look;
            }
        }

        return {.group = group};
    }

    void detail::register_rendering(ecs::Registry& registry) noexcept {
        registry.add_component<Camera>();
        registry.add_component<RenderLight>({.track_removal = true});
        registry.add_component<Light>({.companions = {ecs::component<RenderLight>()}});
        registry.add_component<RenderDecal>({.track_removal = true});
        registry.add_component<Decal>({.companions = {ecs::component<RenderDecal>()}});
        registry.add_component<RenderFakeLight>({.track_removal = true});
        registry.add_component<FakeLight>({.companions = {ecs::component<RenderFakeLight>()}});
        registry.add_component<RenderFlare>({.track_removal = true});
        registry.add_component<Flare>({.companions = {ecs::component<RenderFlare>()}});
        registry.add_component<RenderProbeVolume>({.track_removal = true});
        registry.add_component<ProbeVolume>({.companions = {ecs::component<RenderProbeVolume>()}});
        registry.add_component<RenderReflectionProbe>({.track_removal = true});
        registry.add_component<ReflectionProbe>({.companions = {ecs::component<RenderReflectionProbe>()}});
        registry.add_component<RenderFogVolume>({.track_removal = true});
        registry.add_component<FogVolume>({.companions = {ecs::component<RenderFogVolume>()}});
        registry.add_component<RenderInstance>({.track_removal = true});
        registry.add_component<MeshRenderer>({.track_changes = true, .companions = {ecs::component<RenderInstance>()}});
        registry.add_world_data<WorldScene>();
        registry.add_world_data<ActiveCamera>();
        registry.add_world_data<CameraHistory>();
        registry.add_world_data<WorldLook>();
        registry.add_world_data<ScreenEffects>();
        registry.add_world_data<LostChanges>();

        // An inactive world still gives up its objects, so that its regions can unload.
        registry.add(
            "collect_removed_objects"_sid,
            &collect_removed_objects,
            {.parallel = ecs::Parallel::Single, .runs_inactive = true}
        );
        registry.add("collect_transforms"_sid, &collect_transforms<world::Transform, ecs::Without<DrawTransform>>);
        registry.add("collect_draw_transforms"_sid, &collect_transforms<DrawTransform>);
        registry.add("collect_meshes"_sid, &collect_meshes);
        registry.add("collect_lost_changes"_sid, &collect_lost_changes, {.parallel = ecs::Parallel::Single});
        constexpr ecs::SystemOptions SINGLE{.parallel = ecs::Parallel::Single};
        registry.add("collect_lights"_sid, &collect_lights, SINGLE);
        registry.add("collect_decals"_sid, &collect_decals, SINGLE);
        registry.add("collect_fake_lights"_sid, &collect_fake_lights);
        registry.add("collect_flares"_sid, &collect_flares);
        registry.add("collect_probe_volumes"_sid, &collect_probe_volumes);
        registry.add("collect_reflection_probes"_sid, &collect_reflection_probes);
        registry.add("collect_fog_volumes"_sid, &collect_fog_volumes);
        registry.add("collect_camera"_sid, &collect_camera, {.parallel = ecs::Parallel::Single});
        registry.add("collect_debug_draw"_sid, &collect_debug_draw, {.parallel = ecs::Parallel::Single});
    }

} // namespace wmoge::simulation
