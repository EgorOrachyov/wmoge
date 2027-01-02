// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "systems_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/simulation/rendering.hpp>
#include <wmoge/world/scene_data.generated.hpp>

#include <algorithm>
#include <cmath>

namespace wmoge::simulation {

    namespace {

        [[maybe_unused]] constinit LogCategory LOG_POST_PROCESS{.name = "simulation"};

        constexpr usize MAX_VOLUMES = 32;

        /** @brief What blend_post_process remembers between frames. */
        struct VolumeHistory {
            static constexpr StringView NAME = "wmoge.simulation.VolumeHistory";

            bool has_dropped = false; ///< Warn once until all volumes fit again.
        };

        /** @brief Volume that contains the camera. */
        struct ActiveVolume {
            const PostProcessVolume* volume = nullptr;
            f32                      weight = 0.0f;
        };

        /** @brief Return the strength of a volume at a position, from zero at its border to one. */
        [[nodiscard]] f32
        get_weight(const PostProcessVolume& volume, const wmoge::Transform& placement, const Vec3& position) noexcept {
            if (volume.is_global) {
                return 1.0f;
            }

            const Vec3 local     = math::rotate(math::conjugate(placement.rotation), position - placement.translation);
            const auto get_depth = [](f32 size, f32 scale, f32 offset) {
                return std::abs(size * scale) * 0.5f - std::abs(offset);
            };
            const f32 depth = std::min({
                get_depth(volume.size.x, placement.scale.x, local.x),
                get_depth(volume.size.y, placement.scale.y, local.y),
                get_depth(volume.size.z, placement.scale.z, local.z),
            });
            return depth > 0.0f ? std::min(depth / std::max(volume.blend_distance, 1e-4f), 1.0f) : 0.0f;
        }

        void mix(f32& value, f32 other, f32 weight) noexcept {
            value += (other - value) * weight;
        }

        /** @brief Take a value that cannot be mixed in the middle of the border. */
        template<typename T>
        void take(T& value, const T& other, f32 weight) noexcept {
            value = weight >= 0.5f ? other : value;
        }

        void mix_focus(render::DepthOfField& value, const render::DepthOfField& other, f32 weight) noexcept {
            if (!value.enabled && !other.enabled) {
                return;
            }

            // A closed aperture blurs nothing, so the effect appears slowly as well.
            const auto get_aperture = [](const render::DepthOfField& lens) {
                return lens.enabled ? 1.0f / std::max(lens.f_stop, 0.1f) : 0.0f;
            };
            f32 aperture = get_aperture(value);
            mix(aperture, get_aperture(other), weight);
            if (!value.enabled) {
                value = other;
            } else if (other.enabled) {
                mix(value.focus_distance, other.focus_distance, weight);
                take(value.blade_count, other.blade_count, weight);
            }

            value.enabled = aperture > 1e-4f;
            value.f_stop  = 1.0f / std::max(aperture, 1e-4f);
        }

        void mix_color_table(CameraLook& look, const render::ToneMapping& other, f32 weight) noexcept {
            using Table = schema::AssetRef<render::Texture>;

            Table&                   table = look.post_process.tone_mapping.color_table;
            render::ColorTableBlend& blend = look.color_table_blend;
            if (weight >= 1.0f) {
                table = other.color_table;
                blend = {};
                return;
            }

            // Only two tables can be mixed, so the weaker one of an earlier mix is lost.
            if (blend.weight >= 0.5f) {
                table = Table(blend.table);
            }

            blend = {};
            if (table.handle() != other.color_table.handle()) {
                blend = {.table = other.color_table.handle(), .weight = weight};
            }
        }

        void apply(
            CameraLook&                        look,
            const render::PostProcessSettings& other,
            Flags<PostProcessFlags>            groups,
            f32                                weight
        ) noexcept {
            render::PostProcessSettings& value = look.post_process;
            if (groups.has(PostProcessFlags::AmbientOcclusion)) {
                mix(value.ambient_occlusion.strength, other.ambient_occlusion.strength, weight);
                mix(value.ambient_occlusion.radius, other.ambient_occlusion.radius, weight);
            }

            if (groups.has(PostProcessFlags::Reflections)) {
                take(value.reflections.screen_space, other.reflections.screen_space, weight);
                mix(value.reflections.max_roughness, other.reflections.max_roughness, weight);
            }

            if (groups.has(PostProcessFlags::DepthOfField)) {
                mix_focus(value.depth_of_field, other.depth_of_field, weight);
            }

            if (groups.has(PostProcessFlags::MotionBlur)) {
                mix(value.motion_blur.shutter_time, other.motion_blur.shutter_time, weight);
                mix(value.motion_blur.max_radius, other.motion_blur.max_radius, weight);
            }

            if (groups.has(PostProcessFlags::Exposure)) {
                take(value.exposure.mode, other.exposure.mode, weight);
                mix(value.exposure.ev, other.exposure.ev, weight);
                mix(value.exposure.min_ev, other.exposure.min_ev, weight);
                mix(value.exposure.max_ev, other.exposure.max_ev, weight);
                mix(value.exposure.compensation, other.exposure.compensation, weight);
                mix(value.exposure.speed_up, other.exposure.speed_up, weight);
                mix(value.exposure.speed_down, other.exposure.speed_down, weight);
            }

            if (groups.has(PostProcessFlags::Bloom)) {
                mix(value.bloom.strength, other.bloom.strength, weight);
                mix(value.bloom.radius, other.bloom.radius, weight);
                mix(value.bloom.dirt_strength, other.bloom.dirt_strength, weight);
                take(value.bloom.dirt_texture, other.bloom.dirt_texture, weight);
            }

            if (groups.has(PostProcessFlags::Sparkles)) {
                mix(value.sparkles.strength, other.sparkles.strength, weight);
                mix(value.sparkles.size, other.sparkles.size, weight);
                take(value.sparkles.threshold, other.sparkles.threshold, weight);
                take(value.sparkles.shape, other.sparkles.shape, weight);
            }

            if (groups.has(PostProcessFlags::ToneMapping)) {
                take(value.tone_mapping.curve, other.tone_mapping.curve, weight);
                mix(value.tone_mapping.contrast, other.tone_mapping.contrast, weight);
                mix(value.tone_mapping.saturation, other.tone_mapping.saturation, weight);
                mix_color_table(look, other.tone_mapping, weight);
            }

            if (groups.has(PostProcessFlags::Lens)) {
                mix(value.chromatic_aberration, other.chromatic_aberration, weight);
                mix(value.vignette, other.vignette, weight);
                mix(value.film_grain, other.film_grain, weight);
            }
        }

        void blend_post_process(
            ecs::Context&,
            ecs::Query<
                ecs::Read<PostProcessVolume>,
                ecs::Read<world::Transform>,
                ecs::ReadAny<world::Transform>,
                ecs::ReadAny<DrawTransform>,
                ecs::ReadWorld<ActiveCamera>,
                ecs::ReadWorld<WorldLook>,
                ecs::WriteWorld<CameraLook>,
                ecs::WriteWorld<VolumeHistory>> query
        ) {
            auto& look = query.write_data<CameraLook>();
            look       = {.post_process = query.read_data<WorldLook>().post_process, .color_table_blend = {}};

            const ecs::Entity camera    = query.read_data<ActiveCamera>().entity;
            const auto* const transform = query.find<world::Transform>(camera);
            if (transform == nullptr) {
                return;
            }

            const auto* const                     drawn    = query.find<DrawTransform>(camera);
            const Vec3                            position = (drawn ? drawn->value : transform->value).translation;
            FixedArray<ActiveVolume, MAX_VOLUMES> volumes;
            bool                                  has_dropped = false;
            query.each([&](const PostProcessVolume& volume, const world::Transform& placement) {
                const f32 weight = get_weight(volume, placement.value, position);
                if (weight > 0.0f) {
                    has_dropped =
                        volumes.try_push_back({.volume = &volume, .weight = weight}) == nullptr || has_dropped;
                }
            });
            auto& history = query.write_data<VolumeHistory>();
            if (has_dropped && !history.has_dropped) {
                WG_LOG_WARNING(LOG_POST_PROCESS, "More than {} post-process volumes contain the camera", MAX_VOLUMES);
            }

            history.has_dropped = has_dropped;
            std::ranges::sort(volumes, [](const ActiveVolume& a, const ActiveVolume& b) {
                return a.volume->priority != b.volume->priority ? a.volume->priority < b.volume->priority
                                                                : a.volume < b.volume;
            });
            for (const ActiveVolume& active : volumes) {
                apply(look, active.volume->settings, active.volume->overrides, active.weight);
            }
        }

    } // namespace

    void detail::register_post_process(ecs::Registry& registry) noexcept {
        registry.add_component<PostProcessVolume>();
        registry.add_world_data<CameraLook>();
        registry.add_world_data<VolumeHistory>();
        registry.add("blend_post_process"_sid, &blend_post_process, {.parallel = ecs::Parallel::Single});
    }

} // namespace wmoge::simulation
