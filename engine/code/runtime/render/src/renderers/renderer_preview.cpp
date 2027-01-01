// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "renderer_preview_internal.hpp"

#include "../pipelines_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/copy_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/tonemap_cs.generated.hpp>

namespace wmoge::render {

    using namespace detail;

    Result<Renderer*> create_renderer_preview(RenderSystem& system, Allocator& allocator, const RendererDesc& desc) {
        void* const storage =
            allocator.try_allocate(sizeof(RendererPreview), alignof(RendererPreview), WG_ALLOC_META("renderer"));
        if (storage == nullptr) {
            return StatusCode::OutOfMemory;
        }

        auto* const renderer = std::construct_at(static_cast<RendererPreview*>(storage), allocator, system.get_state());
        if (const Status status = renderer->initialize(desc.target); !status) {
            std::destroy_at(renderer);
            allocator.deallocate(renderer);
            return status;
        }

        return static_cast<Renderer*>(renderer);
    }

    RendererPreview::RendererPreview(Allocator& allocator, RenderSystemState& system) noexcept
        : m_system(system),
          m_draws(allocator)
#if WG_ENABLE_NON_RETAIL
          ,
          m_debug_draw(system)
#endif
    {
    }

    RendererPreview::~RendererPreview() {
        destroy_pipeline(m_system.device, m_copy_pipeline);
    }

    Status RendererPreview::initialize(const RenderTarget& target) noexcept {
        WG_TRY(m_draws.initialize(m_system.settings));
        return set_target(target);
    }

    Status RendererPreview::set_target(const RenderTarget& target) noexcept {
        WG_VERIFY(target.width > 0 && target.height > 0, "Skip rendering while the target has no size");
        if (target.format != m_target.format && m_system.get_library() != nullptr) {
            const auto pipeline = create_graphics_pipeline(
                m_system.device,
                *m_system.get_library(),
                shaders::copy_vs_ps::COPY_PASS,
                {.state = {}, .color_formats = {&target.format, 1}}
            );
            WG_TRY(pipeline.status());
            destroy_pipeline(m_system.device, m_copy_pipeline);
            m_copy_pipeline = pipeline.value();
#if WG_ENABLE_NON_RETAIL
            WG_TRY(m_debug_draw.set_format(target.format));
#endif
        }

        m_target = target;
        return StatusCode::Ok;
    }

    Status RendererPreview::render(const RenderContext& context) noexcept {
        WG_PROFILE_SCOPE("RendererPreview::render");
        ViewState view;
        WG_TRY(make_view(m_system, context, m_target, view));

        const FrameBuild frame{
            .graph  = context.graph,
            .system = m_system,
            .scene  = context.scene.get_state(),
            .view   = view,
        };
        WG_TRY(m_draws.update(frame));

        const rhi::Extent3D extent{.width = m_target.width, .height = m_target.height};
        const Images        images{
            .depth = frame.graph.create_texture("depth", {.format = DEPTH_FORMAT, .extent = extent}),
            .light = frame.graph.create_texture("light", {.format = LIGHT_FORMAT, .extent = extent}),
        };
        add_depth_pass(frame, images);
        add_forward_pass(frame, images);
        add_transparent_pass(frame, images);
        add_output_passes(frame, images, context.target);
#if WG_ENABLE_NON_RETAIL
        m_debug_draw.add(
            frame,
            context.camera,
            context.scene.get_read_packet(),
            images.depth,
            {.texture = context.target, .width = m_target.width, .height = m_target.height, .depth_extent = extent}
        );
#endif
        return StatusCode::Ok;
    }

    void RendererPreview::add_depth_pass(const FrameBuild& frame, const Images& images) const noexcept {
        frame.graph.add_pass(
            "depth",
            [&](rdg::PassBuilder& pass) {
                pass.depth_target(images.depth, rdg::DepthAccess::ReadWrite, rhi::LoadOp::Clear);
                pass.read_index(m_system.geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [this, common = frame.get_common_set()](rdg::PassContext& context) {
                record_draws(
                    context.get_command_buffer(),
                    m_system,
                    m_draws.get_opaque(),
                    DrawPass::Depth,
                    common,
                    m_draws.get_items()
                );
            }
        );
    }

    void RendererPreview::add_forward_pass(const FrameBuild& frame, const Images& images) const noexcept {
        const Vec3 ambient = frame.view.gpu.ambient_luminance * frame.view.gpu.exposure;
        frame.graph.add_pass(
            "forward",
            [&](rdg::PassBuilder& pass) {
                pass.render_target(0, images.light, rhi::LoadOp::Clear, {ambient.x, ambient.y, ambient.z, 1.0f});
                pass.depth_target(images.depth, rdg::DepthAccess::ReadOnly, rhi::LoadOp::Load);
                pass.read_index(m_system.geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [this, common = frame.get_common_set()](rdg::PassContext& context) {
                record_draws(
                    context.get_command_buffer(),
                    m_system,
                    m_draws.get_opaque(),
                    DrawPass::Forward,
                    common,
                    m_draws.get_items()
                );
            }
        );
    }

    void RendererPreview::add_transparent_pass(const FrameBuild& frame, const Images& images) const noexcept {
        if (m_draws.get_transparent().empty()) {
            return;
        }

        frame.graph.add_pass(
            "transparent",
            [&](rdg::PassBuilder& pass) {
                pass.render_target(0, images.light, rhi::LoadOp::Load);
                pass.depth_target(images.depth, rdg::DepthAccess::ReadOnly, rhi::LoadOp::Load);
                pass.read_index(m_system.geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [this, common = frame.get_common_set()](rdg::PassContext& context) {
                record_draws(
                    context.get_command_buffer(),
                    m_system,
                    m_draws.get_transparent(),
                    DrawPass::Transparent,
                    common,
                    m_draws.get_items()
                );
            }
        );
    }

    void RendererPreview::add_output_passes(
        const FrameBuild& frame,
        const Images&     images,
        rdg::TextureRef   target
    ) const noexcept {
        constexpr u32 GROUP_SIZE = 8;

        // The target may not allow writes from compute shaders, so a pixel shader copies the result.
        const rdg::TextureRef color = frame.graph.create_texture(
            "color",
            {.format = rhi::Format::Rgb10A2Unorm, .extent = {.width = m_target.width, .height = m_target.height}}
        );
        frame.graph.add_pass(
            "tonemap",
            [&](rdg::PassBuilder& pass) {
                pass.read(images.light, rhi::ShaderStage::Compute);
                pass.write(color, rhi::ShaderStage::Compute);
            },
            [this, color, light = images.light](rdg::PassContext& context) {
                if (!m_system.pipelines.tonemap) {
                    return;
                }

                const shaders::tonemap_cs::Set2 resources{
                    .light  = context.get_view(light),
                    .output = context.get_view(color),
                };
                rhi::CommandBuffer& commands = context.get_command_buffer();
                commands.bind_pipeline(m_system.pipelines.tonemap);
                commands.bind_resources(2, resources.get_bindings());
                commands.dispatch(
                    (m_target.width + GROUP_SIZE - 1) / GROUP_SIZE,
                    (m_target.height + GROUP_SIZE - 1) / GROUP_SIZE
                );
            }
        );
        frame.graph.add_pass(
            "copy to target",
            [&](rdg::PassBuilder& pass) {
                pass.read(color, rhi::ShaderStage::Pixel);
                pass.render_target(0, target, rhi::LoadOp::DontCare);
            },
            [this, color](rdg::PassContext& context) {
                if (!m_copy_pipeline) {
                    return;
                }

                const shaders::copy_vs_ps::Params params{
                    .is_srgb_target = rhi::get_format_info(m_target.format).is_srgb ? 1u : 0u,
                };
                const shaders::copy_vs_ps::Set2 resources{.image = context.get_view(color)};
                rhi::CommandBuffer&             commands = context.get_command_buffer();
                commands.bind_pipeline(m_copy_pipeline);
                commands.bind_resources(2, resources.get_bindings());
                commands.set_root_constants(params);
                commands.draw(3);
            }
        );
    }

} // namespace wmoge::render
