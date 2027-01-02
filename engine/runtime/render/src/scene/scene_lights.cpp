// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_lights_internal.hpp"

#include "../assets/materials_internal.hpp"

#include <wmoge/core/try.hpp>

#include <algorithm>
#include <bit>
#include <cmath>

namespace wmoge::render::detail {

    Status ShadowTexture::import(rhi::Device& device, rdg::RenderGraph& graph, StringView name, u32 size) noexcept {
        const bool is_new = !texture;
        if (is_new) {
            const auto created = device.create_texture({
                .name   = name,
                .format = DEPTH_FORMAT,
                .extent = {.width = size, .height = size},
                .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::DepthStencil | rhi::TextureUsage::CopySource
                          | rhi::TextureUsage::CopyDestination,
            });
            WG_TRY(created.status());
            texture = created.value();
        }

        constexpr Flags<rhi::ShaderStage> STAGES = rhi::ShaderStage::Pixel | rhi::ShaderStage::Compute;
        ref                                      = graph.import_texture(
            name,
            texture,
            {
                .before        = is_new ? rhi::ResourceState::Undefined : rhi::ResourceState::ShaderRead,
                .after         = rhi::ResourceState::ShaderRead,
                .before_stages = is_new ? Flags<rhi::ShaderStage>() : STAGES,
                .after_stages  = STAGES,
            }
        );
        if (is_new) {
            graph.add_pass(
                "clear shadows",
                [&](rdg::PassBuilder& pass) {
                    pass.depth_target(ref, rdg::DepthAccess::ReadWrite, rhi::LoadOp::Clear);
                },
                [](rdg::PassContext&) {}
            );
        }

        return StatusCode::Ok;
    }

    void ShadowTexture::destroy(rhi::Device& device) noexcept {
        if (texture) {
            device.destroy(texture);
            texture = {};
        }
    }

    Sphere get_light_bounds(const LightDesc& light) noexcept {
        if (light.type == LightType::Point) {
            return {.center = light.position, .radius = light.range};
        }

        // The bounds of a narrow cone touch its tip and its border. Those of a wide one are centered in the border.
        const f32 cosine = std::cos(light.outer_angle);
        if (cosine < 0.7071f) {
            return {
                .center = light.position + light.direction * (light.range * cosine),
                .radius = light.range * std::sin(light.outer_angle),
            };
        }

        const f32 radius = light.range / (2.0f * cosine);
        return {.center = light.position + light.direction * radius, .radius = radius};
    }

    bool is_in_range(const LightDesc& light, const Sphere& bounds) noexcept {
        const Vec3 offset   = bounds.center - light.position;
        const f32  distance = math::length_squared(offset);
        const f32  reach    = light.range + bounds.radius;
        if (distance > reach * reach) {
            return false;
        }

        if (light.type == LightType::Point || distance <= bounds.radius * bounds.radius) {
            return true;
        }

        // Distance from the center to the surface of the cone.
        const f32 along  = math::dot(offset, light.direction);
        const f32 across = std::sqrt(std::max(distance - along * along, 0.0f));
        return std::cos(light.outer_angle) * across - std::sin(light.outer_angle) * along <= bounds.radius
               && along >= -bounds.radius;
    }

    namespace {

        /** @brief Tell whether a new value needs another shadow. Color and strength do not matter. */
        [[nodiscard]] bool has_other_shadow(const LightDesc& a, const LightDesc& b) noexcept {
            return a.type != b.type || a.position != b.position || a.range != b.range || a.flags != b.flags
                   || (a.type == LightType::Spot
                       && (a.direction != b.direction || a.up != b.up || a.outer_angle != b.outer_angle));
        }

    } // namespace

    Status SceneLights::initialize(const RendererSettings& settings) noexcept {
        m_atlas_size = std::bit_floor(settings.shadow_atlas_size);
        WG_TRY(m_lights.try_reserve(settings.max_lights, WG_ALLOC_META("render lights")));
        m_lights.resize(settings.max_lights);
        return m_shadows.initialize(m_atlas_size, settings.max_lights, MAX_VISIBLE_LIGHTS);
    }

    void SceneLights::destroy(rhi::Device& device) noexcept {
        static_atlas.destroy(device);
        final_atlas.destroy(device);
    }

    void SceneLights::set(u32 light, const LightDesc& desc) noexcept {
        LightRecord& record = m_lights[light];
        if (!record.is_alive) {
            record.is_alive = true;
            m_index_count   = std::max(m_index_count, light + 1);
            ++m_count;
        } else if (!desc.flags.has(LightFlag::CastShadow)) {
            m_shadows.remove_light(light);
        } else if (has_other_shadow(record.desc, desc)) {
            m_shadows.change_light(light);
        }

        record.desc = desc;
    }

    void SceneLights::remove(u32 light) noexcept {
        m_shadows.remove_light(light);
        m_lights[light] = {};
        --m_count;
    }

    void SceneLights::change_object(const Sphere& bounds, bool is_static) noexcept {
        for (const u32 light : m_shadows.get_users()) {
            if (is_in_range(m_lights[light].desc, bounds)) {
                m_shadows.change_object(light, is_static);
            }
        }
    }

} // namespace wmoge::render::detail
