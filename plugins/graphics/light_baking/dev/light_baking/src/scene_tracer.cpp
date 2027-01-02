// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_tracer_internal.hpp"

#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/light_baking/shaders/probes_cs.generated.hpp>
#include <wmoge/light_baking/shaders/reflection_cs.generated.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace wmoge::light_baking::detail {

    namespace {

        namespace probes_shader     = shaders::probes_cs;
        namespace reflection_shader = shaders::reflection_cs;

        constexpr u32 PATHS_PER_BATCH  = 64; ///< Of one thread group of probes_cs.
        constexpr u32 VALUES_PER_PROBE = LIGHT_GROUP_COUNT * 4 + 1;
        constexpr f32 MAX_HIDDEN       = 0.25f;  ///< Part of the paths that may start behind surfaces.
        constexpr f32 SKY_LUMINANCE    = 100.0f; ///< Nits in reflections. Compares a dim sky with the lamps.
        constexpr f64 STEP_SECONDS     = 0.05;
        constexpr u32 GROUP_SIZE       = 8; ///< Pixels of reflection_cs along each side.

        /** @brief Storage buffers cannot be empty. */
        template<typename T>
        void add_placeholder(std::vector<T>& values) {
            if (values.empty()) {
                values.emplace_back();
            }
        }

    } // namespace

    SceneTracer::~SceneTracer() {
        static_cast<void>(m_device.wait_idle());
        destroy_sums();
        for (const rhi::BufferHandle buffer : {m_scene, m_nodes, m_triangles, m_lights}) {
            if (buffer) {
                m_device.destroy(buffer);
            }
        }

        for (const rhi::ComputePipelineHandle pipeline : {m_probes_pipeline, m_reflection_pipeline}) {
            if (pipeline) {
                m_device.destroy(pipeline);
            }
        }

        if (m_images.texture) {
            m_device.destroy(m_images.texture);
        }
    }

    bool SceneTracer::initialize(
        const std::string&                       shader_folder,
        const scene_tools::LightBakeSceneSource& scene,
        cooking::CookContext&                    context
    ) {
        ShaderFile engine;
        ShaderFile own;
        for (const auto& [file, name] : {std::pair(&engine, "engine"), std::pair(&own, "light_baking")}) {
            const std::string path = shader_folder + "/" + name + ".wgshaders";
            if (!read_shader_file(path, *file)) {
                context.report(fmt::format("cannot read '{}'. Build the target wmoge_shaders", path));
                return false;
            }
        }

        SceneGeometry geometry;
        if (!collect_geometry(scene, context, geometry)
            || !draw_materials(m_device, engine.get_bytes(), geometry.materials, context, m_images)) {
            return false;
        }

        const auto library = shader::ShaderLibrary::open(own.get_bytes());
        const auto finish  = [&]() -> Status {
            WG_TRY(library.status());
            const auto probes = create_pipeline(m_device, library.value(), probes_shader::TRACE_PASS);
            WG_TRY(probes.status());
            m_probes_pipeline     = probes.value();
            const auto reflection = create_pipeline(m_device, library.value(), reflection_shader::TRACE_PASS);
            WG_TRY(reflection.status());
            m_reflection_pipeline = reflection.value();
            return upload(geometry, scene);
        };
        if (const Status status = finish(); !status) {
            context.report(
                status == StatusCode::OutOfCapacity
                    ? fmt::format("the scene with {} triangles is too large for the GPU", geometry.triangles.size())
                    : fmt::format("cannot prepare the scene for baking: {}", status)
            );
            return false;
        }

        return true;
    }

    Status SceneTracer::upload(SceneGeometry& geometry, const scene_tools::LightBakeSceneSource& scene) {
        std::erase_if(geometry.triangles, [&](BvhTriangle& triangle) {
            const BakedMaterial& material = m_images.materials[triangle.tile];
            triangle.two_sided            = material.two_sided ? 1 : 0;
            return !material.blocks_light;
        });

        std::vector<BvhNode>       nodes = build_bvh(geometry.triangles);
        shaders::trace::TraceScene info;
        info.triangle_count  = static_cast<u32>(geometry.triangles.size());
        info.tiles_per_row   = m_images.tiles_per_row;
        info.tile_size       = MaterialImages::TILE_SIZE;
        info.emission_offset = m_images.get_width();
        auto lights          = collect_lights(scene, info.full_light_count);
        info.light_count     = static_cast<u32>(lights.size());
        add_placeholder(nodes);
        add_placeholder(geometry.triangles);
        add_placeholder(lights);

        const rhi::DeviceCaps& caps = m_device.get_caps();
        if (geometry.triangles.size() * sizeof(BvhTriangle) > std::min(caps.max_buffer_range, caps.max_buffer_size)) {
            return StatusCode::OutOfCapacity;
        }

        const auto fill = [&](rhi::BufferHandle& out_buffer, StringView name, Span<const byte> data) -> Status {
            const auto buffer = create_filled_buffer(m_device, name, data);
            WG_TRY(buffer.status());
            out_buffer = buffer.value();
            return StatusCode::Ok;
        };
        WG_TRY(fill(m_scene, "trace scene", std::as_bytes(Span<const shaders::trace::TraceScene>(&info, 1))));
        WG_TRY(fill(m_nodes, "trace nodes", std::as_bytes(Span<const BvhNode>(nodes))));
        WG_TRY(fill(m_triangles, "trace triangles", std::as_bytes(Span<const BvhTriangle>(geometry.triangles))));
        return fill(m_lights, "trace lights", std::as_bytes(Span<const shaders::trace::BakeLight>(lights)));
    }

    Status SceneTracer::run_steps(u32 item_count, u32 max_count, u32& io_count, const StepFunction& record) {
        for (u32 first = 0; first < item_count;) {
            const u32    count  = std::min(io_count, item_count - first);
            const auto   start  = std::chrono::steady_clock::now();
            const Status status = run_commands(m_device, [&](rhi::CommandBuffer& commands) {
                record(commands, first, count);
                commands.barrier(
                    rhi::Barrier{
                        .buffer        = m_sums,
                        .before        = rhi::ResourceState::ShaderWrite,
                        .after         = rhi::ResourceState::ShaderWrite,
                        .before_stages = rhi::ShaderStage::Compute,
                        .after_stages  = rhi::ShaderStage::Compute,
                    }
                );
            });
            WG_TRY(status);
            first += count;

            // Results do not depend on the size of the steps.
            const std::chrono::duration<f64> time = std::chrono::steady_clock::now() - start;
            if (time.count() > STEP_SECONDS * 2.0) {
                io_count = std::max(io_count / 2, 1u);
            } else if (time.count() < STEP_SECONDS && count == io_count) {
                io_count = std::min(io_count * 2, max_count);
            }
        }

        return StatusCode::Ok;
    }

    template<typename Params>
    void SceneTracer::dispatch(
        rhi::CommandBuffer&        commands,
        rhi::ComputePipelineHandle pipeline,
        const Params&              params,
        u32                        group_count_x,
        u32                        group_count_y
    ) const {
        const shaders::trace::Set1 scene{
            .scene       = {m_scene},
            .nodes       = {m_nodes},
            .triangles   = {m_triangles},
            .bake_lights = {m_lights},
            .materials   = m_device.get_default_view(m_images.texture),
        };
        commands.bind_pipeline(pipeline);
        commands.bind_resources(1, scene.get_bindings());
        commands.bind_resources(2, probes_shader::Set2{.sums = {m_sums}}.get_bindings());
        commands.set_root_constants(params);
        commands.dispatch(group_count_x, group_count_y);
    }

    Status SceneTracer::trace_probes(const scene_tools::ProbeGrid& grid, u32 path_count, ProbeResults& out_results) {
        const u32 probe_count = grid.counts[0] * grid.counts[1] * grid.counts[2];
        const u32 batch_count = std::max(path_count / PATHS_PER_BATCH, 1u);
        WG_TRY(create_sums(probe_count * VALUES_PER_PROBE));

        probes_shader::Params params;
        params.center      = grid.center;
        params.size        = grid.size;
        params.counts      = {grid.counts[0], grid.counts[1], grid.counts[2]};
        params.batch_count = batch_count;
        params.probe_count = probe_count;
        params.sine        = std::sin(grid.rotation);
        params.cosine      = std::cos(grid.rotation);

        const u32 max_count  = m_device.get_caps().max_dispatch_groups;
        u32       step_count = std::min(256u, max_count);
        for (u32 batch = 0; batch < batch_count; ++batch) {
            params.first_batch = batch;
            WG_TRY(run_steps(probe_count, max_count, step_count, [&](auto& commands, u32 first, u32 count) {
                params.first_probe = first;
                dispatch(commands, m_probes_pipeline, params, count, 1);
            }));
        }

        std::vector<Vec4> sums;
        WG_TRY(read_sums(probe_count * VALUES_PER_PROBE, sums));
        const f32 scale    = 1.0f / static_cast<f32>(batch_count * PATHS_PER_BATCH);
        out_results.counts = grid.counts;
        out_results.light.resize(usize{probe_count} * LIGHT_GROUP_COUNT);
        out_results.valid.resize(probe_count);
        for (usize probe = 0; probe < probe_count; ++probe) {
            const Vec4* const values = &sums[probe * VALUES_PER_PROBE];
            for (usize i = 0; i < usize{LIGHT_GROUP_COUNT} * 4; ++i) {
                const f32 factor = i % 4 == 0 ? scale : 2.0f * scale;
                out_results.light[probe * LIGHT_GROUP_COUNT + i / 4][i % 4] =
                    Vec3(values[i].x, values[i].y, values[i].z) * factor;
            }

            out_results.valid[probe] = values[VALUES_PER_PROBE - 1].x * scale <= MAX_HIDDEN ? 1 : 0;
        }

        return StatusCode::Ok;
    }

    Status SceneTracer::trace_reflection(const Vec3& position, u32 path_count, Cubemap& cubemap, f32& out_hidden) {
        const u32 face_pixels = cubemap.size * cubemap.size;
        const u32 groups      = (cubemap.size + GROUP_SIZE - 1) / GROUP_SIZE;
        WG_TRY(create_sums(face_pixels * 6));

        reflection_shader::Params params;
        params.position      = position;
        params.size          = cubemap.size;
        params.sky_luminance = SKY_LUMINANCE;
        u32 step_count       = 1;
        for (u32 face = 0; face < 6; ++face) {
            params.face = face;
            WG_TRY(run_steps(path_count, path_count, step_count, [&](auto& commands, u32 first, u32 count) {
                params.first_path = first;
                params.path_count = count;
                dispatch(commands, m_reflection_pipeline, params, groups, groups);
            }));
        }

        std::vector<Vec4> sums;
        WG_TRY(read_sums(face_pixels * 6, sums));
        const f32 scale  = 1.0f / static_cast<f32>(path_count);
        f64       hidden = 0.0;
        cubemap.pixels.resize(sums.size());
        for (usize i = 0; i < sums.size(); ++i) {
            cubemap.pixels[i] = Vec3(sums[i].x, sums[i].y, sums[i].z) * scale;
            hidden += f64{sums[i].w} * f64{scale};
        }

        out_hidden = static_cast<f32>(hidden / static_cast<f64>(sums.size()));
        return StatusCode::Ok;
    }

    Status SceneTracer::create_sums(u32 count) {
        destroy_sums();
        const auto buffer = m_device.create_buffer({
            .name  = "trace sums",
            .size  = u64{count} * sizeof(Vec4),
            .usage = rhi::BufferUsage::ShaderWrite | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination,
        });
        WG_TRY(buffer.status());
        m_sums = buffer.value();
        return run_commands(m_device, [&](rhi::CommandBuffer& commands) {
            commands.fill_buffer(m_sums, 0, rhi::WHOLE_SIZE, 0);
            commands.barrier(
                rhi::Barrier{
                    .buffer       = m_sums,
                    .before       = rhi::ResourceState::CopyDestination,
                    .after        = rhi::ResourceState::ShaderWrite,
                    .after_stages = rhi::ShaderStage::Compute,
                }
            );
        });
    }

    Status SceneTracer::read_sums(u32 count, std::vector<Vec4>& out_sums) {
        const u64  size   = u64{count} * sizeof(Vec4);
        const auto buffer = m_device.create_buffer({
            .name   = "trace results",
            .size   = size,
            .usage  = rhi::BufferUsage::CopyDestination,
            .memory = rhi::MemoryKind::Readback,
        });
        WG_TRY(buffer.status());
        const Status status = run_commands(m_device, [&](rhi::CommandBuffer& commands) {
            commands.barrier(
                rhi::Barrier{
                    .buffer        = m_sums,
                    .before        = rhi::ResourceState::ShaderWrite,
                    .after         = rhi::ResourceState::CopySource,
                    .before_stages = rhi::ShaderStage::Compute,
                }
            );
            commands.copy_buffer({.source = m_sums, .destination = buffer.value(), .size = size});
        });
        if (status) {
            out_sums.resize(count);
            std::memcpy(out_sums.data(), m_device.get_mapped_data(buffer.value()).data(), static_cast<usize>(size));
        }

        m_device.destroy(buffer.value());
        return status;
    }

    void SceneTracer::destroy_sums() noexcept {
        if (m_sums) {
            m_device.destroy(m_sums);
            m_sums = {};
        }
    }

} // namespace wmoge::light_baking::detail
