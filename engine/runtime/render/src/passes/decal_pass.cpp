// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "decal_pass_internal.hpp"

#include "../log_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/decals_vs_ps.generated.hpp>
#include <wmoge/math/intersection.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        namespace decal_shader = shaders::decals_vs_ps;

        WG_TWEAKABLE(bool, ARE_DECALS_ENABLED, true);

        constexpr rhi::Format COLOR_FORMATS[] = {
            GBuffer::COLOR_FORMATS[0], // Color.
            GBuffer::COLOR_FORMATS[1], // Normal.
            GBuffer::COLOR_FORMATS[2], // Surface.
            GBuffer::COLOR_FORMATS[4], // Light.
        };

        // Also in decals_vs_ps.hlsl.
        constexpr u32 CUBE_VERTICES     = 36;
        constexpr u32 NO_TARGET         = ~0u;
        constexpr u32 DECAL_HAS_NORMAL  = 1 << 0;
        constexpr u32 DECAL_HAS_MASK    = 1 << 1;
        constexpr u32 DECAL_IS_MIRRORED = 1 << 2;

        /** @brief Return whether a texture is either not needed or already loaded. */
        [[nodiscard]] bool is_ready(Textures& textures, Handle<Texture> texture) noexcept {
            const TextureRecord* const record = textures.find(texture);
            return !texture || (record != nullptr && record->texture);
        }

        [[nodiscard]] decal_shader::GpuDecal
        to_gpu_decal(const DecalInstanceDesc& desc, const DecalDesc& asset, const Textures& textures) noexcept {
            const auto get_texture = [&](const auto& texture, TextureUse use) {
                return textures.get_shader_index(texture.handle(), use)
                       | (textures.get_sampler_index(TextureFilter::Linear, TextureWrap::Clamp) << 16);
            };
            const Color tint  = asset.tint;
            u32         flags = math::determinant(desc.transform) < 0.0f ? DECAL_IS_MIRRORED : 0;
            flags |= asset.normal.handle() ? DECAL_HAS_NORMAL : 0;
            flags |= asset.mask.handle() ? DECAL_HAS_MASK : 0;
            return {
                .decal_from_world = math::inverse(desc.transform),
                .world_from_decal = desc.transform,
                .tint             = {tint.r, tint.g, tint.b, tint.a * desc.opacity},
                .emission         = asset.emission,
                .fade_cosine      = std::cos(desc.fade_angle),
                .target           = desc.target ? get_index(desc.target) : NO_TARGET,
                .flags            = flags,
                .color            = get_texture(asset.color, TextureUse::Color),
                .normal           = get_texture(asset.normal, TextureUse::Normal),
                .mask             = get_texture(asset.mask, TextureUse::Mask),
            };
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_decal_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(ARE_DECALS_ENABLED);
    }
#endif

    Sphere get_decal_bounds(const DecalInstanceDesc& decal) noexcept {
        const Affine3& transform = decal.transform;
        const f32      size      = math::length(math::transform_vector(transform, {1.0f, 0.0f, 0.0f}))
                                   + math::length(math::transform_vector(transform, {0.0f, 1.0f, 0.0f}))
                                   + math::length(math::transform_vector(transform, {0.0f, 0.0f, 1.0f}));
        return {.center = transform.get_translation(), .radius = size * 0.5f};
    }

    Status DecalPass::initialize() noexcept {
        WG_TRY(m_visible.try_reserve(m_system.settings.max_decals, WG_ALLOC_META("visible decals")));
        return m_system.pipeline_cache
            .get(decal_shader::DECALS_PASS, {.state = {}, .color_formats = COLOR_FORMATS}, m_pipeline);
    }

    void DecalPass::select(const FrameBuild& frame) noexcept {
        m_visible.clear();
        if (!ARE_DECALS_ENABLED) {
            return;
        }

        frame.scene.get_decals().for_each([&](u32 index, const DecalInstanceDesc& placement) {
            const DecalInstanceDesc  desc  = frame.scene.get_placed_decal(placement);
            const DecalRecord* const asset = m_system.effects.decals.find(desc.decal);
            if (asset == nullptr || !asset->is_loaded || desc.opacity <= 0.0f
                || !is_ready(m_system.textures, asset->desc.color.handle())
                || (desc.target && !frame.scene.is_alive(desc.target))) {
                return;
            }

            const Sphere bounds = get_decal_bounds(desc);
            if (math::overlaps(frame.view.frustum, bounds) && math::try_inverse(desc.transform)) {
                const f32 distance = math::length(bounds.center - frame.view.position);
                m_visible.push_back({
                    .index    = index,
                    .priority = desc.priority,
                    .size     = bounds.radius * frame.view.size_scale / std::max(distance, bounds.radius * 0.5f),
                });
            }
        });

        const auto limit       = static_cast<usize>(m_system.settings.max_visible_decals);
        const bool has_dropped = m_visible.size() > limit;
#if WG_ENABLE_NON_RETAIL
        m_system.debug.effects.decals         = static_cast<u32>(std::min(m_visible.size(), limit));
        m_system.debug.effects.dropped_decals = static_cast<u32>(m_visible.size()) - m_system.debug.effects.decals;
#endif
        if (has_dropped) {
            if (!m_has_dropped) {
                WG_LOG_WARNING(
                    LOG_RENDER,
                    "{} decals are visible. Raise render.max_visible_decals to see all of them",
                    m_visible.size()
                );
            }

            std::ranges::nth_element(
                m_visible,
                m_visible.begin() + static_cast<isize>(limit),
                [](const VisibleDecal& a, const VisibleDecal& b) {
                    return a.priority != b.priority ? a.priority > b.priority
                           : a.size != b.size       ? a.size > b.size
                                                    : a.index < b.index;
                }
            );
            m_visible.resize(limit);
        }

        m_has_dropped = has_dropped;
        std::ranges::sort(m_visible, [](const VisibleDecal& a, const VisibleDecal& b) {
            return a.priority != b.priority ? a.priority < b.priority : a.index < b.index;
        });
    }

    Status DecalPass::add(const FrameBuild& frame, const GBuffer& gbuffer) noexcept {
        WG_PROFILE_SCOPE("DecalPass::add");
        select(frame);
        if (m_visible.empty()) {
            return StatusCode::Ok;
        }

        using decal_shader::GpuDecal;
        const auto count  = static_cast<u32>(m_visible.size());
        const auto memory = frame.system.device.allocate_frame_data(count * sizeof(GpuDecal));
        WG_TRY(memory.status());
        for (u32 i = 0; i < count; ++i) {
            const DecalInstanceDesc desc =
                frame.scene.get_placed_decal(frame.scene.get_decals().get(m_visible[i].index));
            const GpuDecal decal = to_gpu_decal(desc, m_system.effects.decals.get(desc.decal).desc, m_system.textures);
            std::memcpy(memory.value().data.data() + i * sizeof(GpuDecal), &decal, sizeof(GpuDecal));
        }

        const shader::BufferRange decals{
            .buffer = memory.value().buffer,
            .offset = memory.value().offset,
            .size   = count * sizeof(GpuDecal),
        };
        frame.graph.add_pass(
            "decals",
            [&](rdg::PassBuilder& pass) {
                frame.read_common_set(pass);
                pass.read(gbuffer.object, rhi::ShaderStage::Pixel);
                pass.read(gbuffer.depth, rhi::ShaderStage::Pixel);
                pass.render_target(0, gbuffer.color, rhi::LoadOp::Load);
                pass.render_target(1, gbuffer.normal, rhi::LoadOp::Load);
                pass.render_target(2, gbuffer.surface, rhi::LoadOp::Load);
                pass.render_target(3, gbuffer.light, rhi::LoadOp::Load);
            },
            [=, pipeline = m_pipeline, object = gbuffer.object, depth = gbuffer.depth, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                const decal_shader::Set2 resources{
                    .decals         = decals,
                    .gbuffer_object = context.get_view(object),
                    .depth          = context.get_view(depth),
                };
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(1, common.get_bindings());
                    commands.bind_resources(2, resources.get_bindings());
                    commands.draw(CUBE_VERTICES, count);
                }
            }
        );
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
