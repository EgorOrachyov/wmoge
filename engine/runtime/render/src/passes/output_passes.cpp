// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "output_passes_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/color_lut_cs.generated.hpp>
#include <wmoge/engine/shaders/copy_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/tonemap_cs.generated.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace lut_shader     = shaders::color_lut_cs;
        namespace tonemap_shader = shaders::tonemap_cs;

        constexpr u32 TABLE_SIZE = 48; ///< LUT_SIZE in the shader.

    } // namespace

    TonemapPass::~TonemapPass() {
        if (m_table) {
            m_device.destroy(m_table);
        }
    }

    Status TonemapPass::initialize(PipelineCache& pipelines) noexcept {
        const auto table = m_device.create_texture({
            .name   = "color table",
            .type   = rhi::TextureType::Texture3D,
            .format = rhi::Format::Rgba16Float,
            .extent = {.width = TABLE_SIZE, .height = TABLE_SIZE, .depth = TABLE_SIZE},
            .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
        });
        WG_TRY(table.status());
        m_table = table.value();
        WG_TRY(pipelines.get(lut_shader::TABLE_PASS, m_color_lut));
        return pipelines.get(tonemap_shader::TONEMAP_PASS, m_tonemap);
    }

    rdg::TextureRef TonemapPass::add_color_table(
        const FrameBuild&      frame,
        const ToneMapping&     settings,
        const ColorTableBlend& blend
    ) noexcept {
        const Textures& textures  = frame.system.textures;
        const auto      get_table = [&](Handle<Texture> texture) {
            return texture ? textures.get_shader_index(texture, TextureUse::Mask) : 0;
        };
        const TableKey key{
            .curve        = settings.curve,
            .contrast     = settings.contrast,
            .saturation   = settings.saturation,
            .color_table  = get_table(settings.color_table.handle()),
            .other_table  = blend.weight > 0.0f ? get_table(blend.table) : 0,
            .other_weight = std::clamp(blend.weight, 0.0f, 1.0f),
        };
        const bool            is_new = !m_has_table || key != m_key;
        const rdg::TextureRef table  = frame.graph.import_texture(
            "color table",
            m_table,
            {
                .before        = m_has_table ? rhi::ResourceState::ShaderRead : rhi::ResourceState::Undefined,
                .after         = rhi::ResourceState::ShaderRead,
                .before_stages = m_has_table ? rhi::ShaderStage::Compute : Flags<rhi::ShaderStage>(),
                .after_stages  = rhi::ShaderStage::Compute,
                .discard       = is_new && m_has_table,
            }
        );
        if (is_new) {
            const lut_shader::Params params{
                .curve               = static_cast<u32>(key.curve),
                .contrast            = key.contrast,
                .saturation          = key.saturation,
                .color_table         = key.color_table,
                .other_table         = key.other_table,
                .other_weight        = key.other_weight,
                .color_table_sampler = textures.get_sampler_index(TextureFilter::Linear, TextureWrap::Clamp),
            };
            frame.graph.add_pass(
                "color table",
                [&](rdg::PassBuilder& pass) { pass.write(table, rhi::ShaderStage::Compute); },
                [pipeline = m_color_lut, params, table](rdg::PassContext& context) {
                    constexpr u32          GROUP_COUNT = TABLE_SIZE / 4;
                    const lut_shader::Set1 resources{.output = context.get_view(table)};
                    run_shader(context, pipeline, {GROUP_COUNT, GROUP_COUNT, GROUP_COUNT}, nullptr, resources, params);
                }
            );
            m_key       = key;
            m_has_table = true;
        }

        return table;
    }

    rdg::TextureRef TonemapPass::add(
        const FrameBuild&          frame,
        rdg::TextureRef            light,
        rdg::TextureRef            bloom,
        rdg::TextureRef            flares,
        const ExposureResult&      exposure,
        const PostProcessSettings& settings,
        const ColorTableBlend&     table_blend
    ) noexcept {
        const Textures&       textures = frame.system.textures;
        const Handle<Texture> dirt     = settings.bloom.dirt_texture.handle();
        const rdg::TextureRef table    = add_color_table(frame, settings.tone_mapping, table_blend);
        const rhi::Extent3D   extent   = frame.output_extent;
        const rdg::TextureRef color =
            frame.graph.create_texture("color", {.format = rhi::Format::Rgb10A2Unorm, .extent = extent});
        const tonemap_shader::Params params{
            .size                 = {extent.width, extent.height},
            .chromatic_aberration = settings.chromatic_aberration,
            .vignette             = settings.vignette,
            .film_grain           = frame.system.live_settings.film_grain ? settings.film_grain : 0.0f,
            .grain_seed           = frame.system.frame,
            .bloom_strength       = settings.bloom.strength,
            .dirt_strength        = dirt ? settings.bloom.dirt_strength : 0.0f,
            .dirt_texture         = textures.get_shader_index(dirt, TextureUse::Color),
            .dirt_sampler         = textures.get_sampler_index(TextureFilter::Linear, TextureWrap::Clamp),
        };
        frame.graph.add_pass(
            "tonemap",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {light, bloom, flares, table}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                if (exposure.state) {
                    pass.read(exposure.state, rhi::ShaderStage::Compute);
                }

                pass.write(color, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_tonemap, sampler = textures.get_linear_clamp()](rdg::PassContext& context) {
                const tonemap_shader::Set1 resources{
                    .light     = context.get_view(light),
                    .bloom     = context.get_view(bloom),
                    .flares    = context.get_view(flares),
                    .color_lut = context.get_view(table),
                    .exposure =
                        exposure.state ? shader::BufferRange{.buffer = exposure.state_buffer} : exposure.constant,
                    .linear_clamp = sampler,
                    .output       = context.get_view(color),
                };
                run_image_shader(context, pipeline, extent, nullptr, resources, params);
            }
        );
        return color;
    }

    Status CopyPass::set_format(PipelineCache& pipelines, rhi::Format format) noexcept {
        m_is_srgb = rhi::get_format_info(format).is_srgb;
        return pipelines.get(shaders::copy_vs_ps::COPY_PASS, {.state = {}, .color_formats = {&format, 1}}, m_pipeline);
    }

    void CopyPass::add(const FrameBuild& frame, rdg::TextureRef color, rdg::TextureRef target) const noexcept {
        const shaders::copy_vs_ps::Params params{
            .target_size    = frame.get_output_size(),
            .is_srgb_target = m_is_srgb ? 1u : 0u,
        };
        frame.graph.add_pass(
            "copy to target",
            [&](rdg::PassBuilder& pass) {
                pass.read(color, rhi::ShaderStage::Pixel);
                pass.render_target(0, target, rhi::LoadOp::DontCare);
            },
            [pipeline = m_pipeline, params, color](rdg::PassContext& context) {
                const shaders::copy_vs_ps::Set2 resources{.image = context.get_view(color)};
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(2, resources.get_bindings());
                    commands.set_root_constants(params);
                    commands.draw(3);
                }
            }
        );
    }

} // namespace wmoge::render::detail
