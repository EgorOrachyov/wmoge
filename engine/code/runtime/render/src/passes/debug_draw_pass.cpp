// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "../pipelines_internal.hpp"
#include "debug_draw_pass_internal.hpp"

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/try.hpp>
    #include <wmoge/engine/shaders/debug_draw.generated.hpp>
    #include <wmoge/math/projection.hpp>

    #include <algorithm>
    #include <cmath>
    #include <cstring>

namespace wmoge::render::detail {

    namespace {

        namespace shader = shaders::debug_draw;
        using debug_draw::ShapeKind;

        constexpr u32 LETTER_WIDTH  = 8;
        constexpr u32 LETTER_HEIGHT = 16;

        // The shader creates the points of a kind, so these numbers must match debug_draw.hlsl.
        constexpr u32 CIRCLE_SIDES                                             = 32;
        constexpr u32 OUTLINE_LINES[static_cast<usize>(ShapeKind::Count)]      = {12, 96, 64, 68, 32};
        constexpr u32 SURFACE_RECTANGLES[static_cast<usize>(ShapeKind::Count)] = {12, 128, 64, 3 * CIRCLE_SIDES, 32};

        [[nodiscard]] u32 pack(ColorSrgb8 color) noexcept {
            return static_cast<u32>(color.r) | static_cast<u32>(color.g) << 8 | static_cast<u32>(color.b) << 16
                   | static_cast<u32>(color.a) << 24;
        }

        [[nodiscard]] u32 pack_style(f32 width, debug_draw::DepthMode depth, bool is_pixel_size, ShapeKind kind) {
            const auto sixteenths = static_cast<u32>(std::clamp(width * 16.0f, 0.0f, 65'535.0f));
            return sixteenths | static_cast<u32>(depth) << 16 | static_cast<u32>(is_pixel_size) << 18
                   | static_cast<u32>(kind) << 20;
        }

        [[nodiscard]] shader::Shape to_gpu(const debug_draw::DebugShape& shape) noexcept {
            shader::Shape result{
                .color = pack(shape.color),
                .style = pack_style(shape.width, shape.depth, shape.is_pixel_size, shape.kind),
                .taper = shape.taper,
            };
            static_assert(sizeof(result.world_from_shape) == sizeof(shape.world_from_shape));
            std::memcpy(result.world_from_shape, &shape.world_from_shape, sizeof(shape.world_from_shape));
            return result;
        }

        /** @brief Memory of the current frame for an array that is written once from front to back. */
        template<typename T>
        struct FrameArray {
            Status allocate(rhi::Device& device, usize size) noexcept {
                const auto memory = device.allocate_frame_data(size * sizeof(T));
                WG_TRY(memory.status());
                data  = memory.value().data.data();
                range = {.buffer = memory.value().buffer, .offset = memory.value().offset, .size = size * sizeof(T)};
                return StatusCode::Ok;
            }

            void set(usize index, const T& value) noexcept { std::memcpy(data + index * sizeof(T), &value, sizeof(T)); }

            byte*                      data = nullptr;
            wmoge::shader::BufferRange range;
        };

    } // namespace

    DebugDrawPass::~DebugDrawPass() {
        destroy_pipelines();
    }

    void DebugDrawPass::destroy_pipelines() noexcept {
        for (rhi::GraphicsPipelineHandle& pipeline : m_pipelines) {
            destroy_pipeline(m_system.device, pipeline);
        }
    }

    Status DebugDrawPass::set_format(rhi::Format format) noexcept {
        if (format == m_format || m_system.get_library() == nullptr) {
            return StatusCode::Ok;
        }

        // In the order of Pipeline.
        const wmoge::shader::PassId passes[] = {
            shader::SURFACES_PASS,
            shader::OUTLINES_PASS,
            shader::LINES_PASS,
            shader::LETTERS_PASS,
        };
        destroy_pipelines();
        m_format = rhi::Format::Undefined;
        for (usize i = 0; i < PIPELINE_COUNT; ++i) {
            const auto pipeline = create_graphics_pipeline(
                m_system.device,
                *m_system.get_library(),
                passes[i],
                {.state = {}, .color_formats = {&format, 1}}
            );
            WG_TRY(pipeline.status());
            m_pipelines[i] = pipeline.value();
        }

        m_format = format;
        return StatusCode::Ok;
    }

    void DebugDrawPass::add(
        const FrameBuild&  frame,
        const Camera&      camera,
        const FramePacket& packet,
        rdg::TextureRef    depth,
        const Target&      target
    ) noexcept {
        if (m_format == rhi::Format::Undefined) {
            return;
        }

        DrawList     list;
        const Status status = make_draws(packet, list);
        if (!status) {
            if (!m_has_failed) {
                WG_LOG_ERROR(LOG_RENDER, "Cannot draw the debug shapes: {}", status);
            }

            m_has_failed = true;
            return;
        }

        m_has_failed = false;
        if (list.count == 0) {
            return;
        }

        const auto width  = static_cast<f32>(target.width);
        const auto height = static_cast<f32>(target.height);
        const Mat4 clip_from_view =
            math::perspective_infinite(camera.vertical_fov, width / height, camera.near_distance);
        const shader::Params params{
            .clip_from_world = clip_from_view * math::inverse_rigid(camera.world_from_camera),
            .pixel_to_clip   = {2.0f / width, 2.0f / height},
            .pixel_size      = 2.0f * std::tan(camera.vertical_fov * 0.5f) / height,
            .near_distance   = camera.near_distance,
            .depth_scale =
                {static_cast<f32>(target.depth_extent.width) / width,
                 static_cast<f32>(target.depth_extent.height) / height},
            .is_srgb_target = rhi::get_format_info(m_format).is_srgb ? 1u : 0u,
        };
        frame.graph.add_pass(
            "debug draw",
            [&](rdg::PassBuilder& pass) {
                pass.read(depth, rhi::ShaderStage::Pixel);
                pass.render_target(0, target.texture, rhi::LoadOp::Load);
            },
            [this, params, depth, list](rdg::PassContext& context) {
                rhi::CommandBuffer& commands = context.get_command_buffer();
                for (const Draw& draw : Span<const Draw>(list.draws, list.count)) {
                    const shader::Set1 resources{.items = draw.items, .depth = context.get_view(depth)};
                    commands.bind_pipeline(m_pipelines[static_cast<usize>(draw.pipeline)]);
                    commands.bind_resources(1, resources.get_bindings());
                    commands.set_root_constants(params);
                    commands.draw(draw.vertex_count, draw.instance_count);
                }
            }
        );
    }

    Status DebugDrawPass::make_draws(const FramePacket& packet, DrawList& out_list) const noexcept {
        WG_TRY(add_shapes(packet.get_debug_shapes(), Pipeline::Surfaces, out_list));
        WG_TRY(add_shapes(packet.get_debug_shapes(), Pipeline::Outlines, out_list));
        WG_TRY(add_lines(packet.get_debug_lines(), out_list));
        return add_texts(packet.get_debug_texts(), out_list);
    }

    Status DebugDrawPass::add_shapes(
        Span<const debug_draw::DebugShape> shapes,
        Pipeline                           pipeline,
        DrawList&                          out_list
    ) const noexcept {
        const bool is_surface = pipeline == Pipeline::Surfaces;
        const auto is_drawn   = [&](const debug_draw::DebugShape& shape) { return !is_surface || shape.is_filled; };

        // Every kind is one draw, because it has its own number of vertices.
        u32 counts[KIND_COUNT] = {};
        u32 total              = 0;
        for (const debug_draw::DebugShape& shape : shapes) {
            if (is_drawn(shape)) {
                ++counts[static_cast<usize>(shape.kind)];
                ++total;
            }
        }

        if (total == 0) {
            return StatusCode::Ok;
        }

        FrameArray<shader::Shape> items[KIND_COUNT];
        for (usize i = 0; i < KIND_COUNT; ++i) {
            if (counts[i] > 0) {
                WG_TRY(items[i].allocate(m_system.device, counts[i]));
                out_list.draws[out_list.count++] = {
                    .items          = items[i].range,
                    .pipeline       = pipeline,
                    .vertex_count   = 6 * (is_surface ? SURFACE_RECTANGLES[i] : OUTLINE_LINES[i]),
                    .instance_count = counts[i],
                };
            }
        }

        u32 written[KIND_COUNT] = {};
        for (const debug_draw::DebugShape& shape : shapes) {
            if (is_drawn(shape)) {
                const auto kind = static_cast<usize>(shape.kind);
                items[kind].set(written[kind]++, to_gpu(shape));
            }
        }

        return StatusCode::Ok;
    }

    Status DebugDrawPass::add_lines(Span<const debug_draw::DebugLine> lines, DrawList& out_list) const noexcept {
        if (lines.empty()) {
            return StatusCode::Ok;
        }

        FrameArray<shader::Line> items;
        WG_TRY(items.allocate(m_system.device, lines.size()));
        for (usize i = 0; i < lines.size(); ++i) {
            const debug_draw::DebugLine& line = lines[i];
            items.set(
                i,
                {
                    .start = line.start,
                    .color = pack(line.color),
                    .end   = line.end,
                    .style = pack_style(line.width, line.depth, line.is_pixel_size, ShapeKind::Box),
                }
            );
        }

        out_list.draws[out_list.count++] = {
            .items          = items.range,
            .pipeline       = Pipeline::Lines,
            .vertex_count   = 6,
            .instance_count = static_cast<u32>(lines.size()),
        };
        return StatusCode::Ok;
    }

    Status DebugDrawPass::add_texts(Span<const debug_draw::DebugText> texts, DrawList& out_list) const noexcept {
        usize count = 0;
        for (const debug_draw::DebugText& text : texts) {
            count += text.text.size();
        }

        if (count == 0) {
            return StatusCode::Ok;
        }

        FrameArray<shader::Letter> items;
        WG_TRY(items.allocate(m_system.device, count));
        usize index = 0;
        for (const debug_draw::DebugText& text : texts) {
            // Centered above the position, so that the object below stays visible.
            const auto left = -static_cast<f32>(text.text.size() * LETTER_WIDTH / 2);
            for (usize i = 0; i < text.text.size(); ++i) {
                const char letter = text.text.view()[i];
                items.set(
                    index++,
                    {
                        .position = text.position,
                        .color    = pack(text.color),
                        .offset   = {left + static_cast<f32>(i * LETTER_WIDTH), -static_cast<f32>(LETTER_HEIGHT)},
                        .style    = pack_style(0.0f, text.depth, false, ShapeKind::Box),
                        .glyph    = letter >= ' ' && letter <= '~' ? static_cast<u32>(letter) : u32{'?'},
                    }
                );
            }
        }

        out_list.draws[out_list.count++] = {
            .items          = items.range,
            .pipeline       = Pipeline::Letters,
            .vertex_count   = 6,
            .instance_count = static_cast<u32>(count),
        };
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail

#endif
