// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "shadow_pass_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/shadow_clear_vs_ps.generated.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        WG_TWEAKABLE(bool, ARE_SHADOWS_ENABLED, true);
        WG_TWEAKABLE(f32, SHADOW_DISTANCE, 150.0f, 1.0f, 2000.0f); ///< Meters that the cascades cover.

        constexpr u32 NEAR_CASCADES  = 2;    ///< Drawn in every frame.
        constexpr f32 CASCADE_MARGIN = 0.1f; ///< Extra radius of cascades that wait for a frame.

        [[nodiscard]] bool contains(const Sphere& outer, const Sphere& inner) noexcept {
            return math::length(outer.center - inner.center) + inner.radius <= outer.radius;
        }

        void set_tile(rhi::CommandBuffer& commands, const AtlasTile& tile) noexcept {
            commands.set_viewport({
                .x      = static_cast<f32>(tile.x),
                .y      = static_cast<f32>(tile.y),
                .width  = static_cast<f32>(tile.size),
                .height = static_cast<f32>(tile.size),
            });
            commands.set_scissor({.x = tile.x, .y = tile.y, .width = tile.size, .height = tile.size});
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_shadow_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(ARE_SHADOWS_ENABLED);
        panel.tweakable(SHADOW_DISTANCE);
    }
#endif

    bool ShadowPass::are_enabled() noexcept {
        return ARE_SHADOWS_ENABLED;
    }

    ShadowPass::~ShadowPass() {
        m_cascade_texture.destroy(m_system.device);
    }

    Status ShadowPass::initialize() noexcept {
        return m_system.pipeline_cache
            .get(shaders::shadow_clear_vs_ps::CLEAR_PASS, {.state = {}, .depth_format = DEPTH_FORMAT}, m_clear);
    }

    void ShadowPass::add_view(const ShadowView& view, const AtlasTile& tile, Target target, bool clears) noexcept {
        m_draws.push_back({.tile = tile, .view = static_cast<u32>(m_views.size()), .target = target, .clears = clears});
        m_views.push_back(view);
    }

    Status ShadowPass::prepare(const FrameBuild& frame, Span<const VisibleLight> lights, bool is_cut) noexcept {
        WG_PROFILE_SCOPE("ShadowPass::prepare");
        m_views.clear();
        m_draws.clear();
        m_copies.clear();
        WG_TRY(prepare_cascades(frame, is_cut));
        return prepare_lights(frame, lights);
    }

    Status ShadowPass::prepare_cascades(const FrameBuild& frame, bool is_cut) noexcept {
        const shaders::scene::View& view = frame.view.gpu;
        const DirectionalLight&     sun  = frame.scene.get_sun();
        m_cascade_count                  = 0;
        if (!ARE_SHADOWS_ENABLED || !sun.casts_shadow || view.sun_illuminance == Vec3()) {
            m_has_cascades = false;
            return StatusCode::Ok;
        }

        const f32           height = 1.0f / frame.view.size_scale;
        const f32           width  = height * view.resolution.x / view.resolution.y;
        const CascadeCamera camera{
            .position = frame.view.position,
            .forward  = {-view.view_from_world[2][0], -view.view_from_world[2][1], -view.view_from_world[2][2]},
            .tangent  = std::sqrt(width * width + height * height),
        };
        f32 begin = view.near_distance;
        for (u32 i = 0; i < CASCADE_COUNT; ++i) {
            const f32    end    = get_cascade_end(i, CASCADE_COUNT, SHADOW_DISTANCE);
            const Sphere bounds = get_cascade_bounds(camera, begin, end);
            begin               = end;

            // The far ones alternate. Turning the camera quickly draws both.
            Cascade&   cascade = m_cascades[i];
            const bool is_due  = i < NEAR_CASCADES || (m_system.frame + i) % 2 == 0;
            if (!is_due && !is_cut && m_has_cascades && contains(cascade.bounds, bounds)) {
                continue;
            }

            cascade.bounds = bounds;
            cascade.bounds.radius *= i < NEAR_CASCADES ? 1.0f : 1.0f + CASCADE_MARGIN;
            cascade.view = make_cascade_view(cascade.bounds, sun.direction, CASCADE_SIZE);
            cascade.tile = {.x = i % 2 * CASCADE_SIZE, .y = i / 2 * CASCADE_SIZE, .size = CASCADE_SIZE};
            add_view(cascade.view, cascade.tile, Target::Cascades, true);
        }

        m_cascade_count = CASCADE_COUNT;
        m_has_cascades  = true;
        return m_cascade_texture.import(m_system.device, frame.graph, "shadow cascades", CASCADES_SIZE);
    }

    Status ShadowPass::prepare_lights(const FrameBuild& frame, Span<const VisibleLight> lights) noexcept {
        SceneLights&                                  scene = frame.scene.get_lights();
        ShadowCache&                                  cache = scene.get_shadows();
        FixedArray<ShadowRequest, MAX_VISIBLE_LIGHTS> requests;
        for (const VisibleLight& visible : lights) {
            const LightDesc& desc = scene.get_lights()[visible.light].desc;
            if (ARE_SHADOWS_ENABLED && desc.flags.has(LightFlag::CastShadow)) {
                // A tile of a point light shows a quarter of the directions around it.
                const f32 part = desc.type == LightType::Point ? 0.5f : 1.0f;
                requests.push_back({
                    .light      = visible.light,
                    .tile_count = get_side_count(desc.type),
                    .size       = visible.size * part * static_cast<f32>(frame.extent.height),
                    .importance = visible.size,
                });
            }
        }

        // One point light is always possible.
        cache.update(
            requests.as_span(),
            std::max(m_system.settings.max_shadow_tiles_per_frame, ShadowCache::MAX_SIDES)
        );
        for (const ShadowUpdate& update : cache.get_updates()) {
            LightRecord& record = scene.get_lights()[update.light];
            record.drawn        = record.desc;

            const Span<const AtlasTile> tiles = cache.get_tiles(update.light);
            for (u32 side = 0; side < tiles.size(); ++side) {
                ShadowView view = make_light_view(record.drawn, side, tiles[side].size);
                if (update.work == ShadowWork::Everything) {
                    add_view(view, tiles[side], Target::Final, true);
                    continue;
                }

                if (update.work == ShadowWork::Both) {
                    view.objects = ShadowObjects::Static;
                    add_view(view, tiles[side], Target::Static, true);
                }

                m_copies.push_back(tiles[side]);
                view.objects = ShadowObjects::Moving;
                add_view(view, tiles[side], Target::Final, false);
            }
        }

        if (cache.get_users().empty()) {
            return StatusCode::Ok;
        }

        const u32 size = scene.get_atlas_size();
        WG_TRY(scene.static_atlas.import(m_system.device, frame.graph, "static shadows", size));
        return scene.final_atlas.import(m_system.device, frame.graph, "shadow atlas", size);
    }

    void ShadowPass::add_draws(
        const FrameBuild&          frame,
        rdg::GraphName             name,
        Target                     target,
        rdg::TextureRef            texture,
        const VisibilityResult&    visible,
        const shader::BufferRange& views
    ) const noexcept {
        if (std::ranges::find(m_draws, target, &Draw::target) == m_draws.end()) {
            return;
        }

        frame.graph.add_pass(
            name,
            [&](rdg::PassBuilder& pass) {
                pass.depth_target(texture, rdg::DepthAccess::ReadWrite, rhi::LoadOp::Load);
                visible.lists.read(pass);
                pass.read_index(m_system.geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [this, target, visible, views, common = frame.get_common_set()](rdg::PassContext& context) {
                rhi::CommandBuffer& commands = context.get_command_buffer();
                for (const Draw& draw : m_draws) {
                    if (draw.target != target || !m_clear) {
                        continue;
                    }

                    set_tile(commands, draw.tile);
                    if (draw.clears) {
                        commands.bind_pipeline(m_clear);
                        commands.draw(3);
                    }

                    record_shadow_draws(
                        context,
                        m_system,
                        visible.get_shadow_draws(draw.view),
                        views,
                        draw.view,
                        common
                    );
                }
            }
        );
    }

    Status ShadowPass::add(const FrameBuild& frame, const VisibilityResult& visible) noexcept {
        if (m_draws.empty()) {
            return StatusCode::Ok;
        }

        const auto memory = m_system.device.allocate_frame_data(m_views.size() * sizeof(Mat4));
        WG_TRY(memory.status());
        for (usize i = 0; i < m_views.size(); ++i) {
            std::memcpy(memory.value().data.data() + i * sizeof(Mat4), &m_views[i].clip_from_world, sizeof(Mat4));
        }

        const shader::BufferRange views{
            .buffer = memory.value().buffer,
            .offset = memory.value().offset,
            .size   = memory.value().data.size(),
        };
        const SceneLights& lights = frame.scene.get_lights();
        add_draws(frame, "static shadows", Target::Static, lights.static_atlas.ref, visible, views);
        if (!m_copies.empty()) {
            frame.graph.add_pass(
                "copy shadows",
                [&](rdg::PassBuilder& pass) {
                    pass.copy_source(lights.static_atlas.ref);
                    pass.copy_destination(lights.final_atlas.ref);
                },
                [this,
                 source = lights.static_atlas.texture,
                 target = lights.final_atlas.texture](rdg::PassContext& context) {
                    for (const AtlasTile& tile : m_copies) {
                        context.get_command_buffer().copy_texture({
                            .source =
                                {
                                    .texture = source,
                                    .offset  = {.x = tile.x, .y = tile.y},
                                    .extent  = {.width = tile.size, .height = tile.size},
                                },
                            .destination        = target,
                            .destination_offset = {.x = tile.x, .y = tile.y},
                        });
                    }
                }
            );
        }

        add_draws(frame, "moving shadows", Target::Final, lights.final_atlas.ref, visible, views);
        add_draws(frame, "cascades", Target::Cascades, m_cascade_texture.ref, visible, views);
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
