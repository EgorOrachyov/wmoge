// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_probes_internal.hpp"

#include "../log_internal.hpp"
#include "../system_state_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/light_groups_cs.generated.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        namespace shader_code = shaders::light_groups_cs;

        constexpr Flags<rhi::ShaderStage> STAGES     = rhi::ShaderStage::Pixel | rhi::ShaderStage::Compute;
        constexpr u32                     GROUP_SIZE = 4;

        static_assert(LightGroups::COUNT == std::extent_v<decltype(shader_code::Update{}.light)>);

    } // namespace

    Status PersistentTexture::create(rhi::Device& device, const rhi::TextureDesc& desc) noexcept {
        const auto created = device.create_texture(desc);
        WG_TRY(created.status());
        texture = created.value();
        is_new  = true;
        return StatusCode::Ok;
    }

    void PersistentTexture::destroy(rhi::Device& device) noexcept {
        if (texture) {
            device.destroy(texture);
            texture = {};
        }
    }

    void PersistentTexture::import(rdg::RenderGraph& graph, StringView name) noexcept {
        ref = graph.import_texture(
            name,
            texture,
            {
                .before        = is_new ? rhi::ResourceState::Undefined : rhi::ResourceState::ShaderRead,
                .after         = rhi::ResourceState::ShaderRead,
                .before_stages = is_new ? Flags<rhi::ShaderStage>() : STAGES,
                .after_stages  = STAGES,
            }
        );
        is_new = false;
    }

    Status SceneVolumes::initialize(const RendererSettings& settings) noexcept {
        WG_TRY(m_volumes.try_reserve(settings.max_probe_volumes, WG_ALLOC_META("probe volumes")));
        m_volumes.resize(settings.max_probe_volumes);
        return m_atlas.initialize(settings.max_probes, settings.max_probe_volumes);
    }

    void SceneVolumes::destroy() noexcept {
        for (PersistentTexture& texture : m_textures) {
            texture.destroy(m_system.device);
        }
    }

    void SceneVolumes::set(u32 volume, const ProbeVolumeDesc& desc) noexcept {
        ProbeVolumeRecord& record = m_volumes[volume];
        if (!record.is_alive) {
            record.is_alive = true;
            m_index_count   = std::max(m_index_count, volume + 1);
            ++m_count;
        } else if (record.desc.probes != desc.probes) {
            release(record);
        }

        record.desc = desc;
    }

    void SceneVolumes::remove(u32 volume) noexcept {
        release(m_volumes[volume]);
        m_volumes[volume] = {};
        --m_count;
    }

    void SceneVolumes::release(ProbeVolumeRecord& record) noexcept {
        if (record.place) {
            m_atlas.free(*record.place);
            record.place.reset();
        }

        record.is_visible = false;
        record.has_failed = false;
    }

    bool SceneVolumes::create_textures() noexcept {
        constexpr StringView NAMES[] = {"probes red", "probes green", "probes blue"};
        for (u32 i = 0; i < 3; ++i) {
            if (m_textures[i].texture) {
                continue;
            }

            const Status status = m_textures[i].create(
                m_system.device,
                {
                    .name   = NAMES[i],
                    .type   = rhi::TextureType::Texture3D,
                    .format = rhi::Format::Rgba16Float,
                    .extent = {m_atlas.get_size().x, m_atlas.get_size().y, m_atlas.get_size().z},
                    .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
                }
            );
            if (!status) {
                WG_LOG_ERROR(LOG_RENDER, "Cannot create the textures of the light probes: {}", status);
                return false;
            }
        }

        return true;
    }

    void SceneVolumes::update(rdg::RenderGraph& graph, const GroupLight& light) noexcept {
        WG_PROFILE_SCOPE("SceneVolumes::update");
        m_updates.clear();
        if (m_count == 0 && !m_textures[0].texture) {
            return;
        }

        // If too many volumes change at once, the next frame continues with the others.
        const u32 first = m_first_update;
        for (u32 i = 0; i < m_index_count; ++i) {
            const u32          index  = (first + i) % m_index_count;
            ProbeVolumeRecord& record = m_volumes[index];
            if (!record.is_alive || record.has_failed) {
                continue;
            }

            LightProbesRecord* const probes = m_system.light_probes.find_loaded(record.desc.probes);
            if (probes == nullptr) {
                release(record);
                continue;
            }

            if (!record.place) {
                record.counts     = probes->counts;
                record.place      = m_atlas.allocate(probes->counts);
                record.has_failed = !record.place;
                if (record.has_failed) {
                    WG_LOG_ERROR(
                        LOG_RENDER,
                        "No space for a volume with {} x {} x {} light probes. Raise render.max_probes",
                        probes->counts.x,
                        probes->counts.y,
                        probes->counts.z
                    );
                    continue;
                }
            }

            const auto has_changed = [&](u8 group) { return record.light[group] != light[group]; };
            if (!record.is_visible || std::ranges::any_of(probes->groups, has_changed)) {
                if (m_updates.full()) {
                    m_first_update = index;
                    break;
                }

                add_update(graph, record, light);
            }
        }

        if (!m_textures[2].texture) {
            return;
        }

        constexpr StringView NAMES[] = {"probes red", "probes green", "probes blue"};
        for (u32 i = 0; i < 3; ++i) {
            m_textures[i].import(graph, NAMES[i]);
        }

        if (m_updates.empty()) {
            return;
        }

        graph.add_pass(
            "light groups",
            [&](rdg::PassBuilder& pass) {
                for (const Update& update : m_updates) {
                    pass.read(update.values_ref, rhi::ShaderStage::Compute);
                }

                for (const PersistentTexture& texture : m_textures) {
                    pass.write(texture.ref, rhi::ShaderStage::Compute);
                }
            },
            [this](rdg::PassContext& context) {
                const rhi::ComputePipelineHandle pipeline = m_system.pipelines.light_groups;
                if (!pipeline) {
                    return;
                }

                rhi::CommandBuffer& commands = context.get_command_buffer();
                commands.bind_pipeline(pipeline);
                for (const Update& update : m_updates) {
                    const shader_code::Set1 resources{
                        .update = update.params,
                        .values = {.buffer = update.values},
                        .red    = context.get_view(m_textures[0].ref),
                        .green  = context.get_view(m_textures[1].ref),
                        .blue   = context.get_view(m_textures[2].ref),
                    };
                    const auto get_group_count = [](u32 count) { return (count + GROUP_SIZE - 1) / GROUP_SIZE; };
                    commands.bind_resources(1, resources.get_bindings());
                    commands.dispatch(
                        get_group_count(update.counts.x),
                        get_group_count(update.counts.y),
                        get_group_count(update.counts.z)
                    );
                }
            }
        );
    }

    void
    SceneVolumes::add_update(rdg::RenderGraph& graph, ProbeVolumeRecord& record, const GroupLight& light) noexcept {
        if (!create_textures()) {
            return;
        }

        LightProbesRecord&    probes = *m_system.light_probes.find_loaded(record.desc.probes);
        const ProbePlacement& place  = *record.place;
        shader_code::Update   params{};
        params.offset      = place.offset;
        params.group_count = static_cast<u32>(probes.groups.size());
        params.counts      = record.counts;
        params.axes        = {place.axes[0], place.axes[1], place.axes[2]};
        for (usize i = 0; i < probes.groups.size(); ++i) {
            params.light[i] = Vec4(light[probes.groups[i]], 0.0f);
        }

        const auto memory = m_system.device.allocate_frame_data(sizeof(params));
        if (!memory) {
            return; // Try again in the next frame.
        }

        std::memcpy(memory.value().data.data(), &params, sizeof(params));
        if (probes.ref_frame != m_system.frame) {
            probes.ref_frame = m_system.frame;
            probes.ref       = graph.import_buffer(
                "light probes",
                probes.buffer,
                {
                    .before        = rhi::ResourceState::ShaderRead,
                    .after         = rhi::ResourceState::ShaderRead,
                    .before_stages = rhi::ShaderStage::Compute,
                    .after_stages  = rhi::ShaderStage::Compute,
                }
            );
        }

        m_updates.push_back({
            .params     = {.buffer = memory.value().buffer, .offset = memory.value().offset, .size = sizeof(params)},
            .values     = probes.buffer,
            .values_ref = probes.ref,
            .counts     = record.counts,
        });
        record.light      = light;
        record.is_visible = true;
    }

    Status SceneReflections::initialize(const RendererSettings& settings) noexcept {
        WG_TRY(m_probes.try_reserve(settings.max_reflection_probes, WG_ALLOC_META("reflection probes")));
        m_probes.resize(settings.max_reflection_probes);
        return StatusCode::Ok;
    }

    void SceneReflections::destroy() noexcept {
        m_cubemaps.destroy(m_system.device);
    }

    void SceneReflections::set(u32 probe, const ReflectionProbeDesc& desc) noexcept {
        ReflectionProbeRecord& record = m_probes[probe];
        if (!record.is_alive) {
            m_index_count = std::max(m_index_count, probe + 1);
            ++m_count;
        }

        if (!record.is_alive || record.desc.cubemap != desc.cubemap) {
            record = {.is_alive = true};
        }

        record.desc = desc;
    }

    void SceneReflections::remove(u32 probe) noexcept {
        m_probes[probe] = {};
        --m_count;
    }

    void SceneReflections::update(rdg::RenderGraph& graph) noexcept {
        if (m_cubemaps.texture) {
            m_cubemaps.import(graph, "reflection cubemaps");
        }

        u32 copy_count = 0;
        for (u32 i = 0; i < m_index_count; ++i) {
            ReflectionProbeRecord& record = m_probes[i];
            if (!record.is_alive || record.is_visible || record.has_failed) {
                continue;
            }

            const TextureRecord* const cubemap = m_system.textures.find(record.desc.cubemap);
            if (cubemap == nullptr || !cubemap->texture || copy_count == MAX_COPIES || m_has_failed) {
                continue;
            }

            const TextureDesc& desc = cubemap->desc;
            if (!desc.cube || desc.layers != 6 || desc.width != CUBE_SIZE || desc.mips != CUBE_MIP_COUNT
                || desc.format != CUBE_FORMAT || cubemap->first_mip != 0) {
                WG_LOG_ERROR(LOG_RENDER, "A reflection probe needs a baked cubemap of 256 x 256 pixels");
                record.has_failed = true;
                continue;
            }

            const bool is_first = !m_cubemaps.texture;
            if (is_first) {
                const Status status = m_cubemaps.create(
                    m_system.device,
                    {
                        .name        = "reflection cubemaps",
                        .type        = rhi::TextureType::Cube,
                        .format      = to_rhi_format(CUBE_FORMAT),
                        .extent      = {.width = CUBE_SIZE, .height = CUBE_SIZE},
                        .mip_count   = CUBE_MIP_COUNT,
                        .layer_count = static_cast<u32>(m_probes.size()) * 6,
                        .usage       = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination,
                    }
                );
                if (!status) {
                    WG_LOG_ERROR(LOG_RENDER, "Cannot create the cubemaps of the reflection probes: {}", status);
                    m_has_failed = true;
                    return;
                }

                m_cubemaps.import(graph, "reflection cubemaps");
            }

            add_copy_pass(graph, i, is_first);
            record.is_visible = true;
            ++copy_count;
        }
    }

    void SceneReflections::add_copy_pass(rdg::RenderGraph& graph, u32 probe, bool is_first) noexcept {
        const rdg::TextureRef source = m_system.textures.import(graph, m_probes[probe].desc.cubemap);
        graph.add_pass(
            "copy cubemap",
            [&](rdg::PassBuilder& pass) {
                pass.copy_source(source);

                // Later passes read the whole array, but never use places without a probe.
                pass.copy_destination(
                    m_cubemaps.ref,
                    is_first ? rhi::TextureRange() : rhi::TextureRange{.base_layer = probe * 6, .layer_count = 6}
                );
            },
            [=, target = m_cubemaps.texture](rdg::PassContext& context) {
                for (u32 mip = 0; mip < CUBE_MIP_COUNT; ++mip) {
                    context.get_command_buffer().copy_texture({
                        .source          = {.texture = context.get_texture(source), .mip = mip, .layer_count = 6},
                        .destination     = target,
                        .destination_mip = mip,
                        .destination_base_layer = probe * 6,
                    });
                }
            }
        );
    }

} // namespace wmoge::render::detail
