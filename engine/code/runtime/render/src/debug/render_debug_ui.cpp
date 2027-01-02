// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/render/render_services.hpp>

#if WG_ENABLE_NON_RETAIL

    #include "../system_state_internal.hpp"

    #include <wmoge/core/try.hpp>
    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/debug_ui/debug_ui_services.hpp>
    #include <wmoge/di/service_registry.hpp>
    #include <wmoge/render/frame_renderer.hpp>
    #include <wmoge/rhi/device.hpp>
    #include <wmoge/rhi/rhi_services.hpp>

    #include <algorithm>

namespace wmoge::render {

    using namespace detail;

    namespace {

        [[nodiscard]] f64 to_mebibytes(u64 size) noexcept {
            return static_cast<f64>(size) / (1024.0 * 1024.0);
        }

    } // namespace

    /** @brief Shows what the renderer does and changes its debug state. */
    class RenderDebugUi {
    public:
        RenderDebugUi(
            debug_ui::DebugMenu& menu,
            const rhi::Device&   device,
            const FrameRenderer& renderer,
            RenderSystem&        system
        ) noexcept
            : m_menu(menu),
              m_device(device),
              m_renderer(renderer),
              m_system(system),
              m_pages{
                  {this, &RenderDebugUi::draw_overview},
                  {this, &RenderDebugUi::draw_passes},
                  {this, &RenderDebugUi::draw_scene},
                  {this, &RenderDebugUi::draw_shadows},
                  {this, &RenderDebugUi::draw_memory},
                  {this, &RenderDebugUi::draw_image},
                  {this, &RenderDebugUi::draw_views},
                  {this, &RenderDebugUi::draw_tuning},
              } {}

        Status initialize() noexcept {
            constexpr StringView NAMES[PAGE_COUNT] = {
                "Render/Overview",
                "Render/Passes",
                "Render/Scene",
                "Render/Shadows",
                "Render/Memory",
                "Render/Image",
                "Render/Views",
                "Render/Tuning",
            };
            for (usize i = 0; i < PAGE_COUNT; ++i) {
                WG_TRY(m_menu.add_panel(NAMES[i], m_pages[i]));
            }

            return StatusCode::Ok;
        }

        void shutdown() noexcept {
            for (Page& page : m_pages) {
                m_menu.remove_panels(page);
            }
        }

    private:
        static constexpr usize PAGE_COUNT = 8;

        struct Page {
            RenderDebugUi* self                                               = nullptr;
            void (RenderDebugUi::*draw)(debug_ui::DebugPanel& panel) noexcept = nullptr;

            void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept { (self->*draw)(panel); }
        };

        [[nodiscard]] f32 get_gpu_time() const noexcept {
            f32 time = 0.0f;
            for (const rhi::RegionTime& region : m_device.get_region_times()) {
                time += region.depth == 0 ? region.milliseconds : 0.0f;
            }

            return time;
        }

        void draw_overview(debug_ui::DebugPanel& panel) noexcept {
            const VisibilityCounters&    visibility = m_system.get_visibility();
            const rhi::CommandStats      commands   = m_device.get_stats().commands;
            const rdg::RenderGraphStats& graph      = m_renderer.get_stats().graph;
            panel.value("GPU", "{:.2f} ms", get_gpu_time());
            panel.value("Visible objects", visibility.visible_instances);
            panel.value("Hidden objects", visibility.hidden_instances);
            panel.value("Draw commands", visibility.draw_commands);
            panel.value("Triangles", visibility.triangles);
            panel.heading("Recorded commands");
            panel.value("Draws", commands.draws);
            panel.value("Dispatches", commands.dispatches);
            panel.value("Copies", commands.copies);
            panel.value("Barriers", commands.barriers);
            panel.heading("Render graph");
            panel.value("Passes", "{}, {} removed", graph.pass_count, graph.removed_pass_count);
            panel.value("Temporary textures", "{}, {} shared", graph.texture_count, graph.reused_texture_count);
        }

        void draw_passes(debug_ui::DebugPanel& panel) noexcept {
            const Span<const rhi::RegionTime> times = m_device.get_region_times();
            if (times.empty()) {
                panel.text("This GPU cannot measure passes");
            }

            for (const rhi::RegionTime& region : times) {
                FixedString<80> name;
                name.assign(StringView("        ").substr(0, std::min(region.depth, 4u) * 2));
                name.append(region.name);
                panel.value(name, "{:.3f} ms", region.milliseconds);
            }
        }

        void draw_scene(debug_ui::DebugPanel& panel) noexcept {
            RenderSystemState& state = m_system.get_state();
            panel.checkbox("Show bounds", state.debug.shows_bounds);
            panel.checkbox("Show decals, fake lights and flares", state.debug.shows_effects);
            panel.checkbox("Show probes", state.debug.shows_probes);
            panel.checkbox("Show fog volumes", state.debug.shows_fog);
            panel.checkbox("Cull on the CPU", state.debug.view.culls_on_cpu);
            panel.checkbox("Freeze culling", state.debug.view.is_culling_frozen);
            const EffectCounters& effects = state.debug.effects;
            panel.value("Visible decals", "{} of {}", effects.decals, state.settings.max_visible_decals);
            panel.value("Dropped decals", effects.dropped_decals);
            panel.value("Visible fake lights", effects.fake_lights);
            panel.value("Visible flares", effects.flares);
            u32 number = 0;
            state.scenes.for_each([&](SceneHandle, auto* entry) {
                const SceneStats stats = entry->scene.get_stats();
                char             title[32];
                panel.heading(format_to(title, "Scene {}", ++number));
                panel.value("Instances", "{} of {}", stats.instance_count, state.settings.max_instances);
                panel.value("Waiting", stats.waiting_count);
                panel.value("Draw groups", "{} of {}", stats.draw_group_count, state.settings.max_draw_groups);
                panel.value("Decals", "{} of {}", stats.decal_count, state.settings.max_decals);
                panel.value("Fake lights", "{} of {}", stats.fake_light_count, state.settings.max_fake_lights);
                panel.value("Flares", "{} of {}", stats.flare_count, state.settings.max_flares);
                const ProbeAtlas& atlas = entry->scene.get_state().get_volumes().get_atlas();
                panel.value("Probe volumes", "{} of {}", stats.probe_volume_count, state.settings.max_probe_volumes);
                panel.value("Changed probe volumes", stats.updated_volume_count);
                panel.value("Light probes", "{} of {}", atlas.get_probe_count(), state.settings.max_probes);
                panel.value(
                    "Reflection probes",
                    "{} of {}",
                    stats.reflection_probe_count,
                    state.settings.max_reflection_probes
                );
                panel.value("Fog volumes", "{} of {}", stats.fog_volume_count, state.settings.max_fog_volumes);
                panel.value("Uploaded", "{:.2f} MiB", to_mebibytes(stats.uploaded_bytes));
            });
        }

        void draw_shadows(debug_ui::DebugPanel& panel) noexcept {
            RenderSystemState&   state    = m_system.get_state();
            const LightCounters& counters = m_system.get_light_counters();
            panel.checkbox("Show lights", state.debug.shows_lights);
            panel.heading("Point and spot lights");
            panel.value("In the scene", "{} of {}", counters.lights, state.settings.max_lights);
            panel.value("Visible", "{} of {}", counters.visible, MAX_VISIBLE_LIGHTS);
            panel.value("Dropped", counters.dropped);
            panel.heading("Shadow atlas");
            panel.value("Lights with shadow", counters.with_shadow);
            panel.value("Waiting", counters.waiting);
            panel.value("Without space", counters.without_space);
            panel.value("Used space", "{:.0f} %, {} tiles", counters.used_space * 100.0f, counters.tiles);
            panel.value(
                "Drawn tiles",
                "{} of {}",
                counters.updated_tiles,
                std::max(state.settings.max_shadow_tiles_per_frame, ShadowCache::MAX_SIDES)
            );
            panel.heading("Tuning");
            draw_shadow_tuning(panel);
            draw_light_tuning(panel);
        }

        void draw_memory(debug_ui::DebugPanel& panel) noexcept {
            const rhi::DeviceStats  device = m_device.get_stats();
            const RenderSystemStats stats  = m_system.get_stats();
            u64                     used   = 0;
            for (const u64 size : device.memory.used) {
                used += size;
            }

            panel.value("All", "{:.0f} of {:.0f} MiB", to_mebibytes(used), to_mebibytes(device.memory.budget));
            panel.value(
                "Geometry",
                "{:.1f} of {} MiB",
                to_mebibytes(stats.geometry_memory),
                m_system.get_state().settings.geometry_memory_mb
            );
            panel.value("Temporary textures", "{:.0f} MiB", to_mebibytes(m_renderer.get_stats().graph.pool_memory));
            panel.value("Data of one frame", "{:.2f} MiB", to_mebibytes(device.frame_data_used));
            panel.heading("Assets");
            panel.value("Meshes", stats.mesh_count);
            panel.value("Textures", "{}, {} changing", stats.texture_count, stats.changing_textures);
            panel.value("Materials", "{}, {} instances", stats.material_count, stats.material_instance_count);
            panel.value("Waiting geometry", "{:.1f} MiB", to_mebibytes(stats.waiting_bytes));
        }

        void draw_image(debug_ui::DebugPanel& panel) noexcept {
            DebugState& debug = m_system.get_state().debug;
            panel.checkbox("Override the world", debug.overrides_image);
            PostProcessSettings&        image                 = debug.image;
            static constexpr StringView ANTI_ALIASING_NAMES[] = {"None", "TAA", "FSR"};
            const usize                 name_count            = m_system.get_state().upscaler.create != nullptr ? 3 : 2;
            u32                         index                 = static_cast<u32>(image.anti_aliasing);
            if (panel.select("Antialiasing", index, Span<const StringView>(ANTI_ALIASING_NAMES).first(name_count))) {
                image.anti_aliasing = static_cast<AntiAliasing>(index);
            }

            panel.heading("Ambient occlusion");
            panel.slider("Strength", image.ambient_occlusion.strength, 0.0f, 4.0f);
            panel.slider("Radius, m", image.ambient_occlusion.radius, 0.05f, 5.0f);
            panel.heading("Reflections");
            panel.checkbox("Of the image", image.reflections.screen_space);
            panel.slider("Largest roughness", image.reflections.max_roughness, 0.0f, 1.0f);
            panel.heading("Exposure");
            bool is_automatic = image.exposure.mode == ExposureMode::Automatic;
            if (panel.checkbox("Automatic", is_automatic)) {
                image.exposure.mode = is_automatic ? ExposureMode::Automatic : ExposureMode::Fixed;
            }

            panel.slider("Fixed, EV100", image.exposure.ev, -8.0f, 20.0f);
            panel.slider("Minimum, EV100", image.exposure.min_ev, -8.0f, 20.0f);
            panel.slider("Maximum, EV100", image.exposure.max_ev, -8.0f, 20.0f);
            panel.slider("Compensation, EV", image.exposure.compensation, -8.0f, 8.0f);
            panel.slider("Brighter, EV/s", image.exposure.speed_up, 0.1f, 20.0f);
            panel.slider("Darker, EV/s", image.exposure.speed_down, 0.1f, 20.0f);
            panel.heading("Lens");
            panel.slider("Bloom", image.bloom.strength, 0.0f, 1.0f);
            panel.slider("Bloom radius", image.bloom.radius, 0.0f, 1.0f);
            panel.checkbox("Depth of field", image.depth_of_field.enabled);
            panel.slider("Focus, m", image.depth_of_field.focus_distance, 0.05f, 100.0f);
            panel.slider("F-stop", image.depth_of_field.f_stop, 0.5f, 22.0f);
            panel.slider("Blades", image.depth_of_field.blade_count, 0u, 16u);
            panel.slider("Shutter, s", image.motion_blur.shutter_time, 0.0f, 0.1f);
            panel.slider("Sparkles", image.sparkles.strength, 0.0f, 10.0f);
            panel.slider("Sparkle size", image.sparkles.size, 0.0f, 1.0f);
            panel.slider("Sparkle threshold, nt", image.sparkles.threshold, 0.0f, 100'000.0f);
            panel.slider("Chromatic aberration", image.chromatic_aberration, 0.0f, 0.1f);
            panel.slider("Vignette", image.vignette, 0.0f, 1.0f);
            panel.slider("Film grain", image.film_grain, 0.0f, 1.0f);
            panel.heading("Color");
            panel.slider("Contrast", image.tone_mapping.contrast, 0.1f, 4.0f);
            panel.slider("Saturation", image.tone_mapping.saturation, 0.0f, 4.0f);
        }

        void draw_views(debug_ui::DebugPanel& panel) noexcept {
            const auto&    textures = m_system.get_state().debug.textures;
            DebugViewDesc& view     = m_system.get_debug_view();
            panel.select("View", view.view);
            panel.slider("Depth range, m", view.depth_range, 1.0f, 1000.0f);
            panel.heading("Texture");
            const auto* const current = std::ranges::find(textures, StringView(view.texture), &DebugTexture::name);
            auto              index   = static_cast<u32>(current - textures.begin());
            if (panel.select("Name", index, static_cast<u32>(textures.size()), [&](u32 i) {
                    return textures[i].name;
                })) {
                view.texture.assign(textures[index].name);
                view.view = DebugView::Texture;
            }

            panel.slider("Mip", view.mip, 0u, 15u);
            panel.select("Channel", view.channel);
            panel.slider("Black", view.minimum, -10.0f, 10.0f);
            panel.slider("White", view.maximum, -10.0f, 10.0f);
        }

        void draw_tuning(debug_ui::DebugPanel& panel) noexcept {
            draw_view_tuning(panel);
            draw_visibility_tuning(panel);
            panel.heading("Effects");
            draw_baked_light_tuning(panel);
            draw_reflection_tuning(panel);
            draw_sky_tuning(panel);
            draw_cloud_tuning(panel);
            draw_fog_tuning(panel);
            draw_decal_tuning(panel);
            draw_fake_light_tuning(panel);
            draw_flare_tuning(panel);
            draw_taa_tuning(panel);
            draw_focus_tuning(panel);
            draw_exposure_tuning(panel);
        }

    private:
        debug_ui::DebugMenu& m_menu;
        const rhi::Device&   m_device;
        const FrameRenderer& m_renderer;
        RenderSystem&        m_system;
        Page                 m_pages[PAGE_COUNT];
    };

} // namespace wmoge::render

template<>
struct wmoge::di::ServiceTraits<wmoge::render::RenderDebugUi> {
    static constexpr StringView NAME = "render.debug_ui";
};

namespace wmoge::render {

    void register_debug_ui(di::ServiceRegistry& registry) {
        registry.bind<RenderDebugUi>()
            .to_self()
            .with<debug_ui::DebugMenu, rhi::Device, FrameRenderer, RenderSystem>()
            .lifecycle();
        registry.require<RenderDebugUi>();
    }

} // namespace wmoge::render

#endif
