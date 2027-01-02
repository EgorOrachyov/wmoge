// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "flare_pass_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/flares_vs_ps.generated.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        namespace flare_shader  = shaders::flares_cs;
        namespace sprite_shader = shaders::flares_vs_ps;
        using shaders::flares::FlareSprite;

        WG_TWEAKABLE(bool, ARE_FLARES_ENABLED, true);

        // Also in flares.hlsl and flares_cs.hlsl.
        constexpr u32 SPRITE_GLOW = 0xFFFF'FFFF;
        constexpr u32 SPRITE_STAR = 0xFFFF'FFFE;
        constexpr u32 TILE_SIZE   = 16;
        constexpr f32 FADE_SPEED  = 12.0f; ///< Per second.

        [[nodiscard]] u32 get_sprite_texture(const Textures& textures, Handle<Texture> texture, u32 shape) noexcept {
            return texture ? textures.get_shader_index(texture, TextureUse::Color)
                                 | (textures.get_sampler_index(TextureFilter::Linear, TextureWrap::Clamp) << 16)
                           : shape;
        }

        /** @brief Return the brightness of a flare from a direction. It fades in the outer fifth of its cone. */
        [[nodiscard]] f32 get_cone_strength(const FlareDesc& flare, const Vec3& viewer) noexcept {
            constexpr f32 FADE     = 0.8f;
            const Vec3    offset   = viewer - flare.position;
            const f32     distance = math::length(offset);
            if (distance <= 0.0f || flare.cone_angle <= 0.0f) {
                return 0.0f;
            }

            const f32 angle = std::acos(std::clamp(math::dot(offset, flare.direction) / distance, -1.0f, 1.0f));
            return std::clamp((flare.cone_angle - angle) / (flare.cone_angle * (1.0f - FADE)), 0.0f, 1.0f);
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_flare_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(ARE_FLARES_ENABLED);
    }
#endif

    FlarePass::~FlarePass() {
        m_visibility.destroy(m_system.device);
    }

    Status FlarePass::initialize() noexcept {
        PipelineCache& pipelines = m_system.pipeline_cache;
        WG_TRY(pipelines.get(flare_shader::MEASURE_PASS, m_measure));
        WG_TRY(pipelines.get(flare_shader::SELECT_PASS, m_select));
        WG_TRY(pipelines.get(flare_shader::PLACE_PASS, m_place));
        WG_TRY(pipelines.get(flare_shader::FINISH_PASS, m_finish));
        WG_TRY(pipelines.get(sprite_shader::SPRITES_PASS, {.state = {}, .color_formats = {&LIGHT_FORMAT, 1}}, m_draw));
        const u32 capacity = m_system.settings.max_flares;
        WG_TRY(m_visible.try_reserve(capacity, WG_ALLOC_META("visible flares")));
        return m_visibility
            .create(m_system.device, "flare visibility", u64{capacity} * sizeof(flare_shader::FlareVisibility));
    }

    void FlarePass::select(const FrameBuild& frame) noexcept {
        m_visible.clear();
        m_sprite_count = 0;
        frame.scene.get_flares().for_each([&](u32 index, const FlareDesc& desc) {
            const LensFlareRecord* const asset    = m_system.effects.lens_flares.find(desc.flare);
            const f32                    strength = desc.intensity * get_cone_strength(desc, frame.view.position);
            if (asset == nullptr || asset->elements.empty() || strength <= 0.0f) {
                return;
            }

            // Sources behind the camera never show. Those beside the image can still fade out.
            const Vec4 clip  = frame.view.gpu.clip_from_world * Vec4(desc.position, 1.0f);
            const auto count = static_cast<u32>(asset->elements.size());
            if (clip.w > 0.0f && std::max(std::abs(clip.x), std::abs(clip.y)) < clip.w * 1.5f
                && m_sprite_count + count <= MAX_PLACED_SPRITES) {
                m_visible.push_back({.index = index, .strength = strength});
                m_sprite_count += count;
            }
        });
    }

    Status FlarePass::copy_flares(const FrameBuild& frame, PlacedFlares& out) const noexcept {
        // Every binding needs a buffer, even without placed flares.
        const usize source_size   = std::max<usize>(m_visible.size(), 1) * sizeof(flare_shader::FlareSource);
        const usize element_size  = std::max(m_sprite_count, 1u) * sizeof(flare_shader::GpuFlareElement);
        const auto  source_memory = m_system.device.allocate_frame_data(source_size);
        WG_TRY(source_memory.status());
        const auto element_memory = m_system.device.allocate_frame_data(element_size);
        WG_TRY(element_memory.status());
        out.sources = {
            .buffer = source_memory.value().buffer,
            .offset = source_memory.value().offset,
            .size   = source_size,
        };
        out.elements = {
            .buffer = element_memory.value().buffer,
            .offset = element_memory.value().offset,
            .size   = element_size,
        };
        out.source_count = static_cast<u32>(m_visible.size());

        const auto write = [](const auto& memory, u32 index, const auto& value) {
            std::memcpy(memory.value().data.data() + index * sizeof(value), &value, sizeof(value));
        };
        for (u32 i = 0; i < out.source_count; ++i) {
            const FlareDesc&                desc  = frame.scene.get_flares().get(m_visible[i].index);
            const LensFlareRecord&          asset = m_system.effects.lens_flares.get(desc.flare);
            const flare_shader::FlareSource source{
                .position        = desc.position,
                .visibility_slot = m_visible[i].index,
                .color           = Vec3(desc.color.r, desc.color.g, desc.color.b) * m_visible[i].strength,
                .first_element   = out.sprite_count,
                .element_count   = static_cast<u32>(asset.elements.size()),
                .padding         = {},
            };
            write(source_memory, i, source);
            for (const FlareElement& element : asset.elements) {
                const Color                         tint = element.tint;
                const flare_shader::GpuFlareElement gpu{
                    .tint     = Vec3(tint.r, tint.g, tint.b) * tint.a,
                    .position = element.position,
                    .size     = element.size,
                    .texture  = get_sprite_texture(m_system.textures, element.texture.handle(), SPRITE_GLOW),
                    .padding  = {},
                };
                write(element_memory, out.sprite_count++, gpu);
            }
        }

        return StatusCode::Ok;
    }

    Result<rdg::TextureRef> FlarePass::add(
        const FrameBuild& frame,
        const GBuffer&    gbuffer,
        const Inputs&     inputs,
        const Sparkles&   settings
    ) noexcept {
        WG_PROFILE_SCOPE("FlarePass::add");
        const bool has_sparkles = settings.strength > 0.0f && settings.size > 0.0f
                                  && (settings.threshold > 0.0f || m_system.materials.has_sparkles());
        m_visible.clear();
        m_sprite_count = 0;
        if (ARE_FLARES_ENABLED) {
            select(frame);
        }

#if WG_ENABLE_NON_RETAIL
        m_system.debug.effects.flares = static_cast<u32>(m_visible.size());
#endif
        const rdg::TextureRef black = m_system.textures.get_black();
        if (!ARE_FLARES_ENABLED || (!has_sparkles && m_visible.empty())) {
            return black;
        }

        PlacedFlares placed;
        WG_TRY(copy_flares(frame, placed));
        const Vec2u tile_count = {
            (frame.extent.width + TILE_SIZE - 1) / TILE_SIZE,
            (frame.extent.height + TILE_SIZE - 1) / TILE_SIZE,
        };
        rdg::RenderGraph&          graph = frame.graph;
        const flare_shader::Params params{
            .size         = {frame.extent.width, frame.extent.height},
            .tile_count   = tile_count,
            .threshold    = settings.threshold,
            .strength     = settings.strength,
            .sparkle_size = settings.size,
            .shape        = get_sprite_texture(m_system.textures, settings.shape.handle(), SPRITE_STAR),
            .width_scale  = static_cast<f32>(frame.output_extent.height) / static_cast<f32>(frame.output_extent.width),
            .placed_sprite_count = placed.sprite_count,
            .blend               = 1.0f - std::exp(-FADE_SPEED * inputs.delta_time),
            .frame               = m_system.frame,
            .is_cut              = inputs.is_cut ? 1u : 0u,
        };
        const u64            tiles_size = u64{tile_count.x} * tile_count.y * sizeof(flare_shader::SparkleTile);
        const rdg::BufferRef tiles      = graph.create_buffer("sparkle tiles", {.size = tiles_size});
        const rdg::BufferRef counter    = graph.create_buffer("sparkle counter", {.size = sizeof(u32)});
        const rdg::BufferRef arguments  = graph.create_buffer("flare arguments", {.size = sizeof(rhi::DrawArguments)});
        const rdg::BufferRef sprites =
            graph.create_buffer("flare sprites", {.size = (MAX_PLACED_SPRITES + MAX_SPARKLES) * sizeof(FlareSprite)});
        m_visibility.import(graph, "flare visibility");
        graph.add_pass(
            "clear sparkle counter",
            [&](rdg::PassBuilder& pass) { pass.copy_destination(counter); },
            [=](rdg::PassContext& context) {
                context.get_command_buffer().fill_buffer(context.get_buffer(counter), 0, sizeof(u32), 0);
            }
        );

        const FogSet fog      = frame.get_fog_set();
        const auto   add_pass = [&](rdg::GraphName name, rhi::ComputePipelineHandle pipeline, const Vec3u& groups) {
            graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                    fog.read(pass, rhi::ShaderStage::Compute);
                    for (const rdg::TextureRef texture : {inputs.light, gbuffer.light, gbuffer.object, gbuffer.depth}) {
                        pass.read(texture, rhi::ShaderStage::Compute);
                    }

                    for (const rdg::BufferRef buffer : {tiles, sprites, counter, arguments, m_visibility.ref}) {
                        pass.write(buffer, rhi::ShaderStage::Compute);
                    }
                },
                [=, light = inputs.light, visibility = m_visibility.handle, common = frame.get_common_set()](
                    rdg::PassContext& context
                ) {
                    const auto get_range = [&](rdg::BufferRef buffer) {
                        return shader::BufferRange{.buffer = context.get_buffer(buffer)};
                    };
                    flare_shader::Set2 resources{};
                    fog.fill(context, resources);
                    resources.light          = context.get_view(light);
                    resources.gbuffer_light  = context.get_view(gbuffer.light);
                    resources.gbuffer_object = context.get_view(gbuffer.object);
                    resources.depth          = context.get_view(gbuffer.depth);
                    resources.sources        = placed.sources;
                    resources.elements       = placed.elements;
                    resources.visibility     = {.buffer = visibility};
                    resources.tiles          = get_range(tiles);
                    resources.sprites        = get_range(sprites);
                    resources.counter        = get_range(counter);
                    resources.arguments      = get_range(arguments);
                    run_shader(context, pipeline, groups, &common, resources, params);
                }
            );
        };
        if (has_sparkles) {
            const Vec3u groups = {(tile_count.x + 7) / 8, (tile_count.y + 7) / 8, 1};
            add_pass("measure sparkles", m_measure, groups);
            add_pass("select sparkles", m_select, groups);
        }

        if (placed.source_count > 0) {
            add_pass("place flares", m_place, {placed.source_count, 1, 1});
        }

        add_pass("count flares", m_finish, {1, 1, 1});
        return add_sprite_pass(frame, sprites, arguments);
    }

    rdg::TextureRef FlarePass::add_sprite_pass(
        const FrameBuild& frame,
        rdg::BufferRef    sprites,
        rdg::BufferRef    arguments
    ) const noexcept {
        const rdg::TextureRef flares = frame.graph.create_texture(
            "flares",
            {
                .format = LIGHT_FORMAT,
                .extent = {
                    .width  = std::max(frame.output_extent.width / 2, 1u),
                    .height = std::max(frame.output_extent.height / 2, 1u),
                },
            }
        );
        frame.graph.add_pass(
            "flares",
            [&](rdg::PassBuilder& pass) {
                pass.read(sprites, rhi::ShaderStage::Vertex);
                pass.read_indirect(arguments);
                pass.render_target(0, flares, rhi::LoadOp::Clear);
            },
            [=, pipeline = m_draw](rdg::PassContext& context) {
                const sprite_shader::Set1 resources{.sprites = {.buffer = context.get_buffer(sprites)}};
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(1, resources.get_bindings());
                    commands.draw_indirect({.arguments = context.get_buffer(arguments)});
                }
            }
        );
        return flares;
    }

} // namespace wmoge::render::detail
