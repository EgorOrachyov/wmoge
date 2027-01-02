// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/light_baking/gpu_light_baker.hpp>

#include "scene_tracer_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/engine/shaders/material_bake_cs.generated.hpp>
#include <wmoge/reflection/key_builder.hpp>
#include <wmoge/render/light_probes_source.generated.hpp>
#include <wmoge/render/texture_source.generated.hpp>
#include <wmoge/shader/shader_library.hpp>
#include <wmoge/texture_tools/texture_compiler.hpp>

#include <cstring>
#include <memory>
#include <utility>

namespace wmoge::light_baking {

    namespace {

        using namespace detail;
        using reflection::ObjectView;

        constexpr f32 CUBEMAP_QUALITY = 0.1f;

        /** @brief Scene that stays on the GPU for the next result. */
        struct BakeState {
            Fingerprint key;
            SceneTracer tracer;

            BakeState(const Fingerprint& scene_key, rhi::Device& device)
                : key(scene_key),
                  tracer(device) {}
        };

        /** @brief Return a key that changes with the scene and the contents of its assets. */
        [[nodiscard]] Fingerprint
        make_scene_key(const scene_tools::LightBakeSceneSource& scene, const cooking::CookContext& context) {
            auto                   copy = scene; // Views need objects that can change.
            reflection::KeyBuilder key;
            key.add(ObjectView(copy));
            for (const auto& [id, input] : context.get_asset_inputs()) {
                key.add(StringView(input.path));
            }

            return key.finish();
        }

        /** @brief Return the prepared scene, or null after reporting a failure. */
        [[nodiscard]] SceneTracer* prepare_scene(
            const std::string&                       shader_folder,
            const scene_tools::LightBakeSceneSource& scene,
            rhi::Device&                             device,
            cooking::GpuWorker::State&               state,
            cooking::CookContext&                    context
        ) {
            const Fingerprint key = make_scene_key(scene, context);
            if (auto* const old = static_cast<BakeState*>(state.get()); old && old->key == key) {
                return &old->tracer;
            }

            state.reset(); // Release the memory of the last scene first.
            auto next = std::make_shared<BakeState>(key, device);
            if (!next->tracer.initialize(shader_folder, scene, context)) {
                return nullptr;
            }

            state = next;
            return &next->tracer;
        }

    } // namespace

    GpuLightBaker::GpuLightBaker(GpuLightBakerDesc desc)
        : m_desc(std::move(desc)) {}

    GpuLightBaker::~GpuLightBaker() = default;

    u64 GpuLightBaker::get_hash() const {
        std::call_once(m_once, [&] {
            reflection::KeyBuilder key;
            for (const u32 value : {m_desc.probe_paths, m_desc.reflection_size, m_desc.reflection_paths}) {
                key.add(u64{value});
            }

            // Baking itself reports missing files.
            ShaderFile own;
            if (read_shader_file(m_desc.shader_folder + "/light_baking.wgshaders", own)) {
                key.add(own.get_bytes());
            }

            // Of the engine shaders, only this one is used besides those of the materials, which are inputs.
            ShaderFile engine;
            if (read_shader_file(m_desc.shader_folder + "/engine.wgshaders", engine)) {
                const auto library = shader::ShaderLibrary::open(engine.get_bytes());
                const auto pass    = library ? library.value().find_pass(wmoge::shaders::material_bake_cs::SPLIT_PASS)
                                             : StatusCode::NotFound;
                const auto* const variant = pass ? library.value().find_variant(*pass.value()) : nullptr;
                if (variant != nullptr) {
                    key.add(library.value().get_shader_desc(*variant, rhi::ShaderStage::Compute).code);
                }
            }

            const Fingerprint fingerprint = key.finish();
            std::memcpy(&m_hash, &fingerprint, sizeof(m_hash));
        });
        return m_hash;
    }

    bool GpuLightBaker::bake_probes(
        const scene_tools::LightBakeSceneSource& scene,
        const scene_tools::ProbeGrid&            grid,
        cooking::CookContext&                    context
    ) const {
        bool         is_done = false;
        ProbeResults results;
        const bool   has_run = context.run_on_gpu(this, [&](rhi::Device& device, cooking::GpuWorker::State& state) {
            SceneTracer* const tracer = prepare_scene(m_desc.shader_folder, scene, device, state, context);
            if (!tracer) {
                return;
            }

            const Status status = tracer->trace_probes(grid, m_desc.probe_paths, results);
            is_done             = status.is_ok();
            if (!is_done) {
                context.report(fmt::format("cannot trace light: {}", status));
            }
        });
        if (!has_run || !is_done) {
            return false;
        }

        if (!fill_invalid_probes(results)) {
            context.report("all probes of the volume are inside of objects");
            return false;
        }

        render::LightProbesSource desc;
        desc.counts = grid.counts;
        context.add_part(pack_probes(results, desc.groups));
        return context.set_description(ObjectView(desc));
    }

    bool GpuLightBaker::bake_reflection(
        const scene_tools::LightBakeSceneSource& scene,
        const Vec3&                              position,
        cooking::CookContext&                    context
    ) const {
        bool       is_done = false;
        f32        hidden  = 0.0f;
        Cubemap    cubemap{.size = m_desc.reflection_size};
        const bool has_run = context.run_on_gpu(this, [&](rhi::Device& device, cooking::GpuWorker::State& state) {
            SceneTracer* const tracer = prepare_scene(m_desc.shader_folder, scene, device, state, context);
            if (!tracer) {
                return;
            }

            const Status status = tracer->trace_reflection(position, m_desc.reflection_paths, cubemap, hidden);
            is_done             = status.is_ok();
            if (!is_done) {
                context.report(fmt::format("cannot trace light: {}", status));
            }
        });
        if (!has_run || !is_done) {
            return false;
        }

        if (hidden > 0.5f) {
            context.report("the reflection probe is inside of an object");
            return false;
        }

        make_relative(cubemap);
        std::vector<texture_tools::Image> images;
        for (const Cubemap& mip : filter_by_roughness(cubemap)) {
            const usize face_size = usize{mip.size} * mip.size;
            for (usize face = 0; face < 6; ++face) {
                texture_tools::Image& image = images.emplace_back();
                image.width                 = mip.size;
                image.height                = mip.size;
                image.is_linear             = true;
                image.pixels.reserve(face_size);
                for (usize i = 0; i < face_size; ++i) {
                    const Vec3& pixel = mip.pixels[face * face_size + i];
                    image.pixels.emplace_back(pixel.x, pixel.y, pixel.z, 1.0f);
                }
            }
        }

        std::string                    error;
        texture_tools::CompiledTexture texture;
        if (!texture_tools::compile_light_cubemap(images, CUBEMAP_QUALITY, texture, error)) {
            context.report(std::move(error));
            return false;
        }

        for (std::vector<byte>& part : texture.parts) {
            context.add_part(std::move(part));
        }

        return context.set_description(ObjectView(texture.desc));
    }

} // namespace wmoge::light_baking
