// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../passes/decal_pass_internal.hpp"
#include "../system_state_internal.hpp"
#include "streaming_internal.hpp"

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/core/profile.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace wmoge::render::detail {

    namespace {

        constexpr u32 ROUND_FRAMES = 8;

        // Objects behind the camera need half the detail, so that turning around shows nothing blurred.
        constexpr f32 BEHIND_SCALE = 0.5f;

    } // namespace

    void Streaming::update(const SceneState& scene, const StreamingView& view) noexcept {
        WG_PROFILE_FUNCTION();
        if (m_is_complete) {
            return;
        }

        if (m_next_instance == 0) {
            check_effects(scene, view);
        }

        const u32 count = static_cast<u32>(scene.get_spheres().size());
        const u32 end   = std::min(m_next_instance + count / ROUND_FRAMES + 1, count);
        for (u32 i = m_next_instance; i < end; ++i) {
            check_instance(scene, i, view);
        }

        m_is_complete   = end == count;
        m_next_instance = m_is_complete ? 0 : end;
    }

    void Streaming::check_effects(const SceneState& scene, const StreamingView& view) noexcept {
        const auto want = [&](Handle<Texture> handle, f32 size) {
            if (TextureRecord* const texture = m_system.textures.find(handle); texture != nullptr) {
                texture->wanted_scale = std::max(texture->wanted_scale, size * static_cast<f32>(view.height));
            }
        };
        // Within its bounds, an effect fills the view.
        const auto get_size = [&](const Sphere& bounds) {
            const f32 distance = math::length(bounds.center - view.camera.world_from_camera.get_translation());
            return std::min(bounds.radius / std::max(distance, 1e-3f), 1.0f);
        };
        for (const LightRecord& light : scene.get_lights().get_lights()) {
            if (light.is_alive && light.desc.pattern) {
                want(light.desc.pattern, get_size(get_light_bounds(light.desc)));
            }
        }

        scene.get_fake_lights().for_each([&](u32, const FakeLightDesc& light) {
            want(light.pattern, get_size({.center = light.position, .radius = light.range}));
        });
        scene.get_decals().for_each([&](u32, const DecalInstanceDesc& placement) {
            const DecalInstanceDesc  decal = scene.get_placed_decal(placement);
            const DecalRecord* const asset = m_system.effects.decals.find(decal.decal);
            if (asset != nullptr) {
                // The bounds are larger than the image, which makes up for surfaces close to the camera.
                const f32 size = get_size(get_decal_bounds(decal));
                want(asset->desc.color.handle(), size);
                want(asset->desc.normal.handle(), size);
                want(asset->desc.mask.handle(), size);
            }
        });

        // A panorama covers the whole circle, but the view only a part of it.
        const SkySettings& sky           = scene.get_environment().sky;
        const f32          fov           = std::max(view.camera.vertical_fov, 0.01f);
        const f32          panorama_size = 2.0f * std::numbers::pi_v<f32> / fov;
        want(sky.texture, panorama_size);
        want(sky.stars, panorama_size);
        want(sky.sun_texture, sky.sun_size / fov);
        want(scene.get_environment().clouds.weather_map, 1.0f);
        m_system.screen_effects.for_each([&](const ScreenEffectDesc& effect) {
            for (const MaterialTextureSlot& texture : effect.textures) {
                want(texture.texture.handle(), 1.0f);
            }
        });
        scene.get_flares().for_each([&](u32, const FlareDesc& flare) {
            const LensFlareRecord* const asset = m_system.effects.lens_flares.find(flare.flare);
            if (asset != nullptr) {
                for (const FlareElement& element : asset->elements) {
                    want(element.texture.handle(), element.size);
                }
            }
        });
    }

    void Streaming::check_instance(const SceneState& scene, u32 index, const StreamingView& view) noexcept {
        const InstanceRecord& record = scene.get_record(index);
        if (record.draw_set == DrawGroups::NO_SET) {
            return;
        }

        const Sphere& sphere        = scene.get_spheres()[index];
        const Vec3    offset        = sphere.center - view.camera.world_from_camera.get_translation();
        const Vec3    forward       = math::transform_vector(view.camera.world_from_camera, {0.0f, 0.0f, -1.0f});
        const f32     distance      = math::length(offset);
        const f32     size_scale    = 1.0f / std::tan(view.camera.vertical_fov * 0.5f);
        const bool    is_behind     = math::dot(offset, forward) < -sphere.radius;
        const f32     detail        = is_behind ? BEHIND_SCALE : 1.0f;
        MeshRecord&   mesh          = m_system.geometry.get(record.mesh);
        const f32     screen_size   = sphere.radius * size_scale / std::max(distance, 1e-3f) * detail;
        const f32     near_distance = std::max(distance - sphere.radius, view.camera.near_distance);
        const f32     pixels        = 0.5f * static_cast<f32>(view.height) * size_scale / near_distance * detail;
        mesh.wanted_lod             = std::min(mesh.wanted_lod, select_lod(mesh, screen_size));

        // The density belongs to the mesh, so scaled instances show their textures larger or smaller.
        const f32        scale     = mesh.sphere.radius > 0.0f ? sphere.radius / mesh.sphere.radius : 1.0f;
        const auto       materials = scene.get_material_slots(index);
        const LodRecord& lod       = mesh.lods[0];
        for (u32 i = 0; i < lod.submesh_count; ++i) {
            const SubmeshData& submesh = mesh.submeshes[lod.first_submesh + i];
            if (submesh.uv_density <= 0.0f || scale <= 0.0f) {
                continue;
            }

            // Texels across the whole texture that give one texel per pixel.
            const f32 texels = pixels * scale / submesh.uv_density;
            for (const MaterialTexture& entry : m_system.materials.get_textures(materials[submesh.slot])) {
                TextureRecord* const texture = entry.texture ? m_system.textures.find(entry.texture) : nullptr;
                if (texture != nullptr) {
                    texture->wanted_scale = std::max(texture->wanted_scale, texels);
                }
            }
        }
    }

    void Streaming::apply(asset::AssetSystem& assets) noexcept {
        WG_PROFILE_SCOPE("Streaming::apply");
        if (!m_is_complete) {
            return;
        }

        m_is_complete = false;
        m_system.geometry.for_each_mesh([&](MeshRecord& mesh) {
            if (mesh.asset != asset::AssetIndex::Invalid && mesh.lod_count > 0) {
                const u32 coarsest = mesh.lod_count - 1;
                assets.set_wanted_level(mesh.asset, coarsest - std::min(mesh.wanted_lod, coarsest));
            }

            mesh.wanted_lod = MeshData::MAX_LODS;
        });

        const auto quality =
            static_cast<f32>(static_cast<u32>(Quality::High) - static_cast<u32>(m_system.settings.texture_quality));
        m_system.textures.for_each_texture([&](TextureRecord& texture) {
            const TextureDesc& desc = texture.desc;
            if (texture.asset != asset::AssetIndex::Invalid && desc.mips > 0) {
                const auto size = static_cast<f32>(std::max(desc.width, desc.height));
                const f32  mip  = texture.wanted_scale > 0.0f ? std::log2(size / texture.wanted_scale) + quality
                                                              : static_cast<f32>(desc.base_mip);
                const f32  base = static_cast<f32>(desc.base_mip);
                assets.set_wanted_level(
                    texture.asset,
                    static_cast<u32>(base - std::floor(std::clamp(mip, 0.0f, base)))
                );
            }

            texture.wanted_scale = 0.0f;
        });
    }

} // namespace wmoge::render::detail
