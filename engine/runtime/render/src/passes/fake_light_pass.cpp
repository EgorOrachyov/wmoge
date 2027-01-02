// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "fake_light_pass_internal.hpp"

#include "view_cells_pass_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/fake_lights_vs_ps.generated.hpp>
#include <wmoge/math/intersection.hpp>

#include <cstring>

namespace wmoge::render::detail {

    namespace {

        namespace light_shader = shaders::fake_lights_vs_ps;

        WG_TWEAKABLE(bool, ARE_FAKE_LIGHTS_ENABLED, true);

        [[nodiscard]] LightDesc to_light(const FakeLightDesc& desc) noexcept {
            return {
                .type        = desc.type,
                .position    = desc.position,
                .direction   = desc.direction,
                .up          = desc.up,
                .color       = desc.color,
                .intensity   = desc.intensity,
                .range       = desc.range,
                .inner_angle = 0.0f,
                .outer_angle = desc.outer_angle,
                .pattern     = desc.pattern,
                .flags       = {},
            };
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_fake_light_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(ARE_FAKE_LIGHTS_ENABLED);
    }
#endif

    Status FakeLightPass::initialize() noexcept {
        WG_TRY(m_visible.try_reserve(m_system.settings.max_fake_lights, WG_ALLOC_META("visible fake lights")));
        return m_system.pipeline_cache.get(
            light_shader::LIGHTS_PASS,
            {.state = {}, .color_formats = {&GBuffer::COLOR_FORMATS[4], 1}},
            m_pipeline
        );
    }

    Status FakeLightPass::add(const FrameBuild& frame, const GBuffer& gbuffer) noexcept {
        WG_PROFILE_SCOPE("FakeLightPass::add");
        const SceneObjects<FakeLightDesc>& lights = frame.scene.get_fake_lights();
        m_visible.clear();
        if (ARE_FAKE_LIGHTS_ENABLED) {
            lights.for_each([&](u32 index, const FakeLightDesc& desc) {
                if (desc.intensity > 0.0f && math::overlaps(frame.view.frustum, get_light_bounds(to_light(desc)))) {
                    m_visible.push_back(index);
                }
            });
        }

#if WG_ENABLE_NON_RETAIL
        m_system.debug.effects.fake_lights = static_cast<u32>(m_visible.size());
#endif
        if (m_visible.empty()) {
            return StatusCode::Ok;
        }

        using GpuLight            = shaders::scene::Light;
        const auto   count        = static_cast<u32>(m_visible.size());
        const u64    size         = count * sizeof(GpuLight);
        rhi::Device& device       = m_system.device;
        const auto   light_memory = device.allocate_frame_data(size);
        WG_TRY(light_memory.status());
        const auto bounds_memory = device.allocate_frame_data(count * sizeof(Sphere));
        WG_TRY(bounds_memory.status());
        static_assert(sizeof(Sphere) == sizeof(Vec4));
        for (u32 i = 0; i < count; ++i) {
            const LightDesc desc   = to_light(lights.get(m_visible[i]));
            const GpuLight  light  = to_gpu_light(desc, m_system.textures);
            const Sphere    bounds = get_light_bounds(desc);
            std::memcpy(light_memory.value().data.data() + i * sizeof(light), &light, sizeof(light));
            std::memcpy(bounds_memory.value().data.data() + i * sizeof(bounds), &bounds, sizeof(bounds));
        }

        light_shader::Set2 resources{};
        resources.fake_lights = {
            .buffer = light_memory.value().buffer,
            .offset = light_memory.value().offset,
            .size   = size,
        };
        resources.bounds = {
            .buffer = bounds_memory.value().buffer,
            .offset = bounds_memory.value().offset,
            .size   = count * sizeof(Sphere),
        };
        frame.graph.add_pass(
            "fake lights",
            [&](rdg::PassBuilder& pass) {
                frame.read_common_set(pass);
                for (const rdg::TextureRef texture :
                     {gbuffer.color, gbuffer.normal, gbuffer.surface, gbuffer.object, gbuffer.depth}) {
                    pass.read(texture, rhi::ShaderStage::Pixel);
                }

                pass.render_target(0, gbuffer.light, rhi::LoadOp::Load);
            },
            [=, pipeline = m_pipeline, common = frame.get_common_set()](rdg::PassContext& context) {
                light_shader::Set2 bindings = resources;
                bindings.gbuffer_color      = context.get_view(gbuffer.color);
                bindings.gbuffer_normal     = context.get_view(gbuffer.normal);
                bindings.gbuffer_surface    = context.get_view(gbuffer.surface);
                bindings.gbuffer_object     = context.get_view(gbuffer.object);
                bindings.depth              = context.get_view(gbuffer.depth);
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(1, common.get_bindings());
                    commands.bind_resources(2, bindings.get_bindings());
                    commands.draw(6, count);
                }
            }
        );
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
