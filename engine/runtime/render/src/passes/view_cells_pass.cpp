// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "view_cells_pass_internal.hpp"

#include "../log_internal.hpp"
#include "../quality_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/view_cells_cs.generated.hpp>
#include <wmoge/math/intersection.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <utility>

namespace wmoge::render::detail {

    namespace {

        WG_TWEAKABLE(bool, ARE_LIGHTS_ENABLED, true);
        WG_TWEAKABLE(bool, IS_BAKED_LIGHT_ENABLED, true);      ///< Otherwise, the light of the environment applies.
        WG_TWEAKABLE(f32, SHADOW_BIAS, 1.5f, 0.0f, 10.0f);     ///< Texels.
        WG_TWEAKABLE(f32, SHADOW_SOFTNESS, 1.5f, 0.0f, 10.0f); ///< Radius of the filter in texels.

        using GpuLight = shaders::scene::Light;
        using shaders::scene::LightInfo;
        using shaders::scene::ShadowTile;

        // Also in cells.hlsl and scene.hlsl.
        constexpr Vec3u CELL_COUNT = {32, 18, 32};
        constexpr u32   CELL_WORDS =
            (MAX_VISIBLE_LIGHTS + MAX_VISIBLE_VOLUMES + MAX_VISIBLE_REFLECTION_PROBES + MAX_VISIBLE_FOG_VOLUMES) / 32;
        constexpr u32 CELL_GROUP_SIZE   = 4;
        constexpr u32 LIGHT_SPOT        = 1 << 0;
        constexpr u32 LIGHT_HAS_SHADOW  = 1 << 1;
        constexpr u32 LIGHT_HAS_PATTERN = 1 << 2;
        constexpr u32 FOG_IS_SPHERE     = 1 << 0;
        constexpr u32 FOG_REMOVES       = 1 << 1;

        /** @brief Return the light in candela. A cone shines as strongly as a lamp that sends all its light forward. */
        [[nodiscard]] Vec3 get_intensity(const LightDesc& desc) noexcept {
            const f32 angle = desc.type == LightType::Point ? 4.0f * std::numbers::pi_v<f32> : std::numbers::pi_v<f32>;
            return Vec3(desc.color.r, desc.color.g, desc.color.b) * (desc.intensity / angle);
        }

        /** @brief Return the lengths of the edges of a box. */
        [[nodiscard]] Vec3 get_box_size(const Affine3& transform) noexcept {
            const auto get_length = [&](usize axis) {
                return math::length(Vec3(transform[0][axis], transform[1][axis], transform[2][axis]));
            };
            return {get_length(0), get_length(1), get_length(2)};
        }

        /** @brief Return the map to meters from the center along the axes of the box. */
        [[nodiscard]] Affine3 get_local_from_world(const Affine3& transform, const Vec3& size) noexcept {
            Affine3 result = math::inverse(transform);
            for (usize axis = 0; axis < 3; ++axis) {
                result[axis] = result[axis] * size[axis];
            }

            return result;
        }

    } // namespace

    GpuLight to_gpu_light(const LightDesc& desc, const Textures& textures) noexcept {
        GpuLight light{};
        light.position      = desc.position;
        light.range         = desc.range;
        light.intensity     = get_intensity(desc);
        light.source_radius = desc.source_radius;
        light.fog_intensity = desc.fog_intensity;
        if (desc.type == LightType::Spot) {
            const LightAxes axes  = get_light_axes(desc.direction, desc.up);
            const f32       outer = std::cos(desc.outer_angle);
            const f32       inner = std::cos(std::min(desc.inner_angle, desc.outer_angle));
            light.direction       = desc.direction;
            light.right           = axes.right;
            light.up              = axes.up;
            light.cone_scale      = 1.0f / std::max(inner - outer, 1e-3f);
            light.cone_offset     = -outer * light.cone_scale;
            light.pattern_scale   = 1.0f / std::tan(desc.outer_angle);
            light.flags           = LIGHT_SPOT;
            if (desc.pattern) {
                light.flags |= LIGHT_HAS_PATTERN;
                light.pattern = textures.get_shader_index(desc.pattern, TextureUse::Color)
                                | (textures.get_sampler_index(TextureFilter::Linear, TextureWrap::Clamp) << 16);
            }
        }

        return light;
    }

#if WG_ENABLE_NON_RETAIL
    void draw_baked_light_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(IS_BAKED_LIGHT_ENABLED);
    }

    void draw_light_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(ARE_LIGHTS_ENABLED);
        panel.tweakable(SHADOW_BIAS);
        panel.tweakable(SHADOW_SOFTNESS);
    }
#endif

    ViewCellsPass::~ViewCellsPass() {
        m_cells.destroy(m_system.device);
    }

    Status ViewCellsPass::initialize() noexcept {
        WG_TRY(m_system.pipeline_cache.get(shaders::view_cells_cs::FILL_PASS, m_pipeline));
        const u64 count = u64{CELL_COUNT.x} * CELL_COUNT.y * CELL_COUNT.z * CELL_WORDS;
        return m_cells.create(m_system.device, "view cells", count * sizeof(u32));
    }

    void ViewCellsPass::select_lights(const FrameBuild& frame) noexcept {
        WG_PROFILE_SCOPE("ViewCellsPass::select_lights");
        m_lights.clear();
#if WG_ENABLE_NON_RETAIL
        m_system.debug.lights = {.lights = frame.scene.get_lights().get_count()};
#endif
        if (!ARE_LIGHTS_ENABLED) {
            return;
        }

        // The smallest light is at the front while the list is full.
        const auto is_larger = [](const VisibleLight& a, const VisibleLight& b) {
            return a.size != b.size ? a.size > b.size : a.light < b.light;
        };
        const Span<const LightRecord> records = frame.scene.get_lights().get_lights();
        u32                           found   = 0;
        for (u32 i = 0; i < records.size(); ++i) {
            const LightDesc& desc = records[i].desc;
            if (!records[i].is_alive || desc.intensity <= 0.0f) {
                continue;
            }

            const Sphere bounds = get_light_bounds(desc);
            if (!math::overlaps(frame.view.frustum, bounds)) {
                continue;
            }

            // Inside its range, a light fills the view.
            const f32          distance = math::length(bounds.center - frame.view.position);
            const VisibleLight light{
                .light = i,
                .size  = bounds.radius * frame.view.size_scale / std::max(distance, bounds.radius * 0.5f),
            };
            if (++found <= MAX_VISIBLE_LIGHTS) {
                m_lights.push_back(light);
                if (found == MAX_VISIBLE_LIGHTS) {
                    std::ranges::make_heap(m_lights, is_larger);
                }
            } else if (is_larger(light, m_lights.front())) {
                std::ranges::pop_heap(m_lights, is_larger);
                m_lights.back() = light;
                std::ranges::push_heap(m_lights, is_larger);
            }
        }

        std::ranges::sort(m_lights, is_larger);
        const bool has_dropped = found > MAX_VISIBLE_LIGHTS;
        if (has_dropped && !m_has_dropped) {
            WG_LOG_WARNING(
                LOG_RENDER,
                "{} lights are visible. Only the {} largest on screen shine",
                found,
                MAX_VISIBLE_LIGHTS
            );
        }

        m_has_dropped = has_dropped;
#if WG_ENABLE_NON_RETAIL
        m_system.debug.lights.visible = static_cast<u32>(m_lights.size());
        m_system.debug.lights.dropped = found - static_cast<u32>(m_lights.size());
#endif
    }

    void ViewCellsPass::insert_box(const VisibleBox& box, VisibleVolumes& volumes, bool& has_dropped) noexcept {
        const auto is_first = [](const VisibleBox& a, const VisibleBox& b) {
            return a.priority != b.priority ? a.priority > b.priority
                   : a.order != b.order     ? a.order < b.order
                                            : a.index < b.index;
        };
        if (volumes.full()) {
            has_dropped = true;
            if (!is_first(box, volumes.back())) {
                return;
            }

            volumes.pop_back();
        }

        volumes.push_back(box);
        for (usize i = volumes.size() - 1; i > 0 && is_first(volumes[i], volumes[i - 1]); --i) {
            std::swap(volumes[i], volumes[i - 1]);
        }
    }

    template<typename Record>
    ViewCellsPass::VisibleVolumes
    ViewCellsPass::select_boxes(const FrameBuild& frame, Span<const Record> records, bool& has_dropped) noexcept {
        VisibleVolumes result;
        for (u32 i = 0; i < records.size(); ++i) {
            const Record& record = records[i];
            if (!record.is_visible) {
                continue;
            }

            const f32    radius = math::length(get_box_size(record.desc.transform)) * 0.5f;
            const Sphere bounds{.center = record.desc.transform.get_translation(), .radius = radius};
            if (!math::overlaps(frame.view.frustum, bounds) || !math::try_inverse(record.desc.transform)) {
                continue;
            }

            // Smaller boxes cover larger ones, because they describe their place better.
            insert_box({.index = i, .priority = record.desc.priority, .order = radius}, result, has_dropped);
        }

        return result;
    }

    Status ViewCellsPass::copy_boxes(const FrameBuild& frame, IndirectInputs& out) noexcept {
        m_volume_count     = 0;
        m_reflection_count = 0;
        if (!IS_BAKED_LIGHT_ENABLED) {
            return StatusCode::Ok;
        }

        bool                 has_dropped = false;
        const SceneVolumes&  volumes     = frame.scene.get_volumes();
        const VisibleVolumes selected    = select_boxes(frame, volumes.get_volumes(), has_dropped);
        FixedArray<shaders::scene::ProbeVolume, MAX_VISIBLE_VOLUMES> gpu_volumes;
        for (const VisibleBox& box : selected) {
            const ProbeVolumeRecord& volume    = volumes.get_volumes()[box.index];
            const Affine3&           transform = volume.desc.transform;
            const Vec3               size      = get_box_size(transform);
            gpu_volumes.push_back({
                .local_from_world = get_local_from_world(transform, size),
                .atlas_from_world =
                    volumes.get_atlas().get_atlas_from_unit(*volume.place, volume.counts) * math::inverse(transform),
                .half_size      = size * 0.5f,
                .blend_distance = volume.desc.blend_distance,
            });
        }

        if (!gpu_volumes.empty()) {
            const auto range = copy_to_frame(m_system.device, std::as_bytes(gpu_volumes.as_span()));
            WG_TRY(range.status());
            out.volumes = range.value();
            for (u32 i = 0; i < 3; ++i) {
                out.probes[i] = volumes.get_texture(i);
            }
        }

        const SceneReflections& reflections = frame.scene.get_reflections();
        const VisibleVolumes    probes      = select_boxes(frame, reflections.get_probes(), has_dropped);
        FixedArray<shaders::scene::ReflectionProbe, MAX_VISIBLE_REFLECTION_PROBES> gpu_probes;
        for (const VisibleBox& box : probes) {
            const ReflectionProbeDesc& desc = reflections.get_probes()[box.index].desc;
            const Vec3                 size = get_box_size(desc.transform);
            gpu_probes.push_back({
                .local_from_world = get_local_from_world(desc.transform, size),
                .half_size        = size * 0.5f,
                .blend_distance   = desc.blend_distance,
                .position         = desc.transform.get_translation(),
                .cubemap          = box.index,
            });
        }

        if (!gpu_probes.empty()) {
            const auto range = copy_to_frame(m_system.device, std::as_bytes(gpu_probes.as_span()));
            WG_TRY(range.status());
            out.reflections = range.value();
            out.cubemaps    = reflections.get_texture();
        }

        m_volume_count     = static_cast<u32>(gpu_volumes.size());
        m_reflection_count = static_cast<u32>(gpu_probes.size());
        if (has_dropped && !m_has_dropped_boxes) {
            WG_LOG_WARNING(
                LOG_RENDER,
                "Too many probe volumes or reflection probes are visible. Only the {} most important ones of each "
                "apply",
                MAX_VISIBLE_VOLUMES
            );
        }

        m_has_dropped_boxes = has_dropped;
        return StatusCode::Ok;
    }

    Status ViewCellsPass::copy_fog_volumes(const FrameBuild& frame, FogVolumes& out) noexcept {
        m_fog_count                                      = 0;
        const f32                          grid_distance = get_fog_distance();
        const SceneObjects<FogVolumeDesc>& scene         = frame.scene.get_fog_volumes();
        if (grid_distance <= 0.0f) {
            return StatusCode::Ok;
        }

        // Large volumes come first, because smaller ones change their fog.
        bool           has_dropped = false;
        VisibleVolumes visible;
        scene.for_each([&](u32 index, const FogVolumeDesc& desc) {
            const Sphere bounds{
                .center = desc.transform.get_translation(),
                .radius = math::length(get_box_size(desc.transform)) * 0.5f,
            };
            const Vec3 in_view = math::transform_point(frame.view.gpu.view_from_world, bounds.center);
            if (-in_view.z - bounds.radius < grid_distance && math::overlaps(frame.view.frustum, bounds)
                && math::try_inverse(desc.transform)) {
                insert_box({.index = index, .order = -bounds.radius}, visible, has_dropped);
            }
        });
        const auto to_vec3 = [](const Color& color) { return Vec3(color.r, color.g, color.b); };
        FixedArray<shaders::scene::FogVolume, MAX_VISIBLE_FOG_VOLUMES> volumes;
        for (const VisibleBox& box : visible) {
            const FogVolumeDesc& desc      = scene.get(box.index);
            const Vec3           size      = get_box_size(desc.transform);
            const f32            frequency = 1.0f / std::max(desc.noise_scale, 0.01f);
            out.has_fog                    = out.has_fog || desc.blend == FogBlend::Add;
            volumes.push_back({
                .local_from_world = get_local_from_world(desc.transform, size),
                .half_size        = size * 0.5f,
                .edge_falloff     = desc.edge_falloff,
                .albedo           = to_vec3(desc.albedo),
                .density          = std::max(desc.density, 0.0f),
                .emission         = to_vec3(desc.emission),
                .anisotropy       = desc.anisotropy,
                .noise_offset     = desc.noise_velocity * (frame.view.gpu.time * frequency),
                .noise_frequency  = frequency,
                .noise_amount     = desc.noise_amount,
                .flags            = (desc.shape == FogShape::Sphere ? FOG_IS_SPHERE : 0)
                                    | (desc.blend == FogBlend::Remove ? FOG_REMOVES : 0),
                .padding          = {},
            });
        }

        if (!volumes.empty()) {
            const auto range = copy_to_frame(m_system.device, std::as_bytes(volumes.as_span()));
            WG_TRY(range.status());
            out.volumes = range.value();
        }

        m_fog_count = static_cast<u32>(volumes.size());
        if (has_dropped && !m_has_dropped_fog) {
            WG_LOG_WARNING(
                LOG_RENDER,
                "Too many fog volumes are visible. Only the {} largest ones apply",
                MAX_VISIBLE_FOG_VOLUMES
            );
        }

        m_has_dropped_fog = has_dropped;
        return StatusCode::Ok;
    }

    Status ViewCellsPass::copy_lights(
        const FrameBuild& frame,
        const ShadowPass& shadows,
        bool              uses_taa,
        LightInputs&      out
    ) noexcept {
        rhi::Device&                                 device   = m_system.device;
        const SceneLights&                           scene    = frame.scene.get_lights();
        const ShadowCache&                           cache    = scene.get_shadows();
        const Span<const ShadowPass::Cascade>        cascades = shadows.get_cascades();
        FixedArray<VisibleLight, MAX_VISIBLE_LIGHTS> shining;
        usize                                        tile_count = cascades.size();
        const auto                                   get_state  = [&](u32 light) {
            return ShadowPass::are_enabled() ? cache.get_state(light) : ShadowState::None;
        };
        for (const VisibleLight& visible : m_lights) {
            const ShadowState state = get_state(visible.light);
            if (state != ShadowState::Waiting) {
                shining.push_back(visible);
                tile_count += state == ShadowState::Ready ? cache.get_tiles(visible.light).size() : 0;
            }
        }

        // Shaders expect lights without a history in fog at the start.
        const auto others   = std::ranges::partition(shining, [&](const VisibleLight& visible) {
            return scene.get_lights()[visible.light].desc.flags.has(LightFlag::FastInFog);
        });
        const auto allocate = [&](usize size, shader::BufferRange& range, void*& data) -> Status {
            const auto memory = device.allocate_frame_data(size);
            WG_TRY(memory.status());
            data  = memory.value().data.data();
            range = {.buffer = memory.value().buffer, .offset = memory.value().offset, .size = size};
            return StatusCode::Ok;
        };
        const auto write = [](void* data, usize index, const auto& value) {
            std::memcpy(static_cast<byte*>(data) + index * sizeof(value), &value, sizeof(value));
        };

        // The memory of the GPU is slow to read, so entries are written once and in order.
        void* light_data = nullptr;
        void* tile_data  = nullptr;
        if (!shining.empty()) {
            WG_TRY(allocate(shining.size() * sizeof(GpuLight), out.lights, light_data));
        }

        if (tile_count > 0) {
            WG_TRY(allocate(tile_count * sizeof(ShadowTile), out.tiles, tile_data));
        }

        u32 tile = 0;
        for (const ShadowPass::Cascade& cascade : cascades) {
            write(tile_data, tile++, make_shadow_tile(cascade.view, cascade.tile, ShadowPass::CASCADES_SIZE));
        }

        for (usize i = 0; i < shining.size(); ++i) {
            const u32          index  = shining[i].light;
            const LightRecord& record = scene.get_lights()[index];
            GpuLight           light  = to_gpu_light(record.desc, m_system.textures);
            const Color&       group  = frame.scene.get_light_groups().colors[record.desc.light_group];
            light.intensity           = light.intensity * Vec3(group.r, group.g, group.b);
            if (get_state(index) == ShadowState::Ready) {
                light.flags |= LIGHT_HAS_SHADOW;
                light.first_tile                  = tile;
                const Span<const AtlasTile> tiles = cache.get_tiles(index);
                for (u32 side = 0; side < tiles.size(); ++side) {
                    const ShadowView view = make_light_view(record.drawn, side, tiles[side].size);
                    write(tile_data, tile++, make_shadow_tile(view, tiles[side], scene.get_atlas_size()));
                }
            }

            write(light_data, i, light);
        }

        const LightInfo info{
            .light_count      = static_cast<u32>(shining.size()),
            .fast_light_count = static_cast<u32>(shining.size() - others.size()),
            .cascade_count    = static_cast<u32>(cascades.size()),
            .sample_count     = get_shadow_sample_count(m_system.live_settings.shadow_quality),
            .noise_frame      = uses_taa ? m_system.frame : 0,
            .softness         = SHADOW_SOFTNESS,
            .bias             = SHADOW_BIAS + SHADOW_SOFTNESS,
            .atlas_size       = static_cast<f32>(scene.get_atlas_size()),
            .cascades_size    = static_cast<f32>(ShadowPass::CASCADES_SIZE),
            .volume_count     = m_volume_count,
            .reflection_count = m_reflection_count,
            .fog_volume_count = m_fog_count,
        };
        const auto info_range = copy_to_frame(device, info);
        WG_TRY(info_range.status());
        out.info        = info_range.value();
        m_shining_count = info.light_count;
        if (!cache.get_users().empty()) {
            out.atlas = scene.final_atlas;
        }

        if (!cascades.empty()) {
            out.cascades = shadows.get_cascade_texture();
        }

#if WG_ENABLE_NON_RETAIL
        LightCounters& counters = m_system.debug.lights;
        for (const VisibleLight& visible : m_lights) {
            const ShadowState state = get_state(visible.light);
            counters.with_shadow += state == ShadowState::Ready ? 1 : 0;
            counters.waiting += state == ShadowState::Waiting ? 1 : 0;
            counters.without_space += state == ShadowState::NoSpace ? 1 : 0;
        }

        for (const ShadowUpdate& update : cache.get_updates()) {
            counters.updated_tiles += static_cast<u32>(cache.get_tiles(update.light).size());
            ++counters.updated_lights;
            counters.updated_static += update.work != ShadowWork::Moving ? 1 : 0;
        }

        for (const u32 user : cache.get_users()) {
            for (const AtlasTile& used : cache.get_tiles(user)) {
                ++counters.tiles;
                counters.used_space += std::pow(static_cast<f32>(used.size) / info.atlas_size, 2.0f);
            }
        }
#endif
        return StatusCode::Ok;
    }

    Result<CellInputs> ViewCellsPass::add(const FrameBuild& frame, const ShadowPass& shadows, bool uses_taa) noexcept {
        CellInputs inputs;
        WG_TRY(copy_boxes(frame, inputs.indirect));
        WG_TRY(copy_fog_volumes(frame, inputs.fog));
        WG_TRY(copy_lights(frame, shadows, uses_taa, inputs.lights));
        if (m_shining_count + m_volume_count + m_reflection_count + m_fog_count > 0) {
            m_cells.import(frame.graph, "view cells");

            // The pass itself reads the lights, but not the cells.
            FrameBuild cells_frame = frame;
            cells_frame.lights     = {.info = inputs.lights.info, .lights = inputs.lights.lights};
            cells_frame.indirect   = inputs.indirect;
            add_cells_pass(cells_frame, inputs.fog);
            inputs.lights.cells = m_cells;
        }

        return inputs;
    }

    void ViewCellsPass::add_cells_pass(const FrameBuild& frame, const FogVolumes& fog) const noexcept {
        frame.graph.add_pass(
            "view cells",
            [&](rdg::PassBuilder& pass) {
                pass.write(m_cells.ref, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [pipeline = m_pipeline,
             cells    = m_cells.handle,
             indirect = frame.get_indirect_set().inputs,
             volumes  = fog.volumes.buffer ? fog.volumes : frame.view.no_info,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const shaders::view_cells_cs::Set2 resources{
                    .probe_volumes     = indirect.volumes,
                    .reflection_probes = indirect.reflections,
                    .fog_volumes       = volumes,
                    .cells             = {.buffer = cells},
                };
                constexpr Vec3u GROUPS = {
                    (CELL_COUNT.x + CELL_GROUP_SIZE - 1) / CELL_GROUP_SIZE,
                    (CELL_COUNT.y + CELL_GROUP_SIZE - 1) / CELL_GROUP_SIZE,
                    (CELL_COUNT.z + CELL_GROUP_SIZE - 1) / CELL_GROUP_SIZE,
                };
                run_shader(context, pipeline, GROUPS, &common, resources);
            }
        );
    }

} // namespace wmoge::render::detail
