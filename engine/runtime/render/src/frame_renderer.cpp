// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"
#include "system_state_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/jobs/job_context.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/render/frame_renderer.hpp>
#include <wmoge/render/render_scene.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/render/renderer.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/uploader.hpp>

#include <algorithm>

namespace wmoge::render {

    FrameRenderer::FrameRenderer(
        Allocator&          allocator,
        rhi::Device&        device,
        rhi::Uploader&      uploader,
        RenderSystem&       system,
        asset::AssetSystem& assets,
        jobs::JobRegistry&  frame_jobs
#if WG_ENABLE_NON_RETAIL
        ,
        debug_ui::DebugMenu* debug_menu
#endif
    ) noexcept
        : m_device(device),
          m_uploader(uploader),
          m_system(system),
          m_assets(assets),
          m_frame_jobs(frame_jobs),
          m_graph(allocator, device)
#if WG_ENABLE_NON_RETAIL
          ,
          m_debug_menu(debug_menu)
#endif
    {
    }

    Status FrameRenderer::initialize(const FrameRendererDesc& desc) noexcept {
        if (desc.max_recording_threads == 0 || desc.max_batch_count == 0) {
            return StatusCode::InvalidArgument;
        }

        m_desc = desc;
        WG_TRY(m_graph.initialize());

        const auto begin   = [](jobs::JobContext&, void* data) noexcept { static_cast<FrameRenderer*>(data)->begin(); };
        const auto apply   = [](jobs::JobContext&, void* data) noexcept { static_cast<FrameRenderer*>(data)->apply(); };
        const auto prepare = [](jobs::JobContext&, void* data) noexcept {
            static_cast<FrameRenderer*>(data)->prepare();
        };
        const auto build  = [](jobs::JobContext&, void* data) noexcept { static_cast<FrameRenderer*>(data)->build(); };
        const auto submit = [](jobs::JobContext&, void* data) noexcept { static_cast<FrameRenderer*>(data)->submit(); };

        // Every item is one thread that takes batches until none is left, so an item can own a recording slot.
        const auto record = [](jobs::JobContext& context, void* data) noexcept {
            static_cast<FrameRenderer*>(data)->record(context.get_range().begin);
        };
        const auto get_thread_count = [](void* data) noexcept -> u32 {
            const auto& self = *static_cast<FrameRenderer*>(data);
            return self.m_is_compiled ? std::min(self.m_graph.get_batch_count(), self.m_desc.max_recording_threads) : 0;
        };
        WG_TRY(m_frame_jobs.add_main_thread("render_begin"_sid, begin, {.data = this}));
        WG_TRY(m_frame_jobs.add_single("render_apply"_sid, apply, {.data = this}));
        WG_TRY(m_frame_jobs.add_single("render_prepare"_sid, prepare, {.data = this}));
        WG_TRY(m_frame_jobs.add_single("render_build"_sid, build, {.data = this}));
        WG_TRY(m_frame_jobs.add_parallel("render_record"_sid, record, {.count = get_thread_count, .data = this}));
        return m_frame_jobs.add_single("render_submit"_sid, submit, {.data = this});
    }

    void FrameRenderer::shutdown() noexcept {
        close_window();
        m_graph.shutdown();
    }

    Status FrameRenderer::open_window(rhi::SwapchainHandle swapchain, StringId renderer) noexcept {
        WG_VERIFY(!m_is_running && !m_renderer, "Open one window between frames");
        const rhi::SwapchainInfo info   = m_device.get_swapchain_info(swapchain);
        const RenderTarget       target = {.width = info.width, .height = info.height, .format = info.format};
        const auto               handle = m_system.create_renderer({.implementation = renderer, .target = target});
        WG_TRY(handle.status());
        m_renderer      = handle.value();
        m_swapchain     = swapchain;
        m_target        = target;
        m_window_width  = info.width;
        m_window_height = info.height;
        return StatusCode::Ok;
    }

    void FrameRenderer::close_window() noexcept {
        WG_VERIFY(!m_is_running, "Close the window between frames");
        if (m_renderer) {
            m_system.destroy_renderer(m_renderer);
            m_renderer  = {};
            m_swapchain = {};
        }
    }

    Status FrameRenderer::begin_frame(u32 window_width, u32 window_height) noexcept {
        WG_PROFILE_SCOPE("FrameRenderer::begin_frame");
        WG_VERIFY(!m_is_running, "End the previous frame first");
        m_is_running  = true;
        m_is_compiled = false;
        m_image       = {};
        m_status      = m_device.begin_frame();
        if (m_status && m_renderer && window_width > 0 && window_height > 0) {
            m_status = acquire(window_width, window_height);
        }

        return m_status;
    }

    Status FrameRenderer::acquire(u32 width, u32 height) noexcept {
        if (m_is_outdated || width != m_window_width || height != m_window_height) {
            WG_TRY(m_device.resize(m_swapchain, width, height));
            m_window_width  = width;
            m_window_height = height;

            const rhi::SwapchainInfo info = m_device.get_swapchain_info(m_swapchain);
            m_target                      = {.width = info.width, .height = info.height, .format = info.format};
            WG_TRY(m_system.get_renderer(m_renderer).set_target(m_target));
        }

        const auto image = m_device.acquire(m_swapchain);
        WG_TRY(image.status());
        m_is_outdated = image.value().state != rhi::SwapchainState::Ready;
        m_image       = image.value().texture;
        return StatusCode::Ok;
    }

    Status FrameRenderer::end_frame() noexcept {
        WG_VERIFY(m_is_running, "Begin a frame first");
        m_device.end_frame();
        m_system.get_state().is_drawing = false;
        m_is_running                    = false;
        return m_status;
    }

    void FrameRenderer::check(Status status) noexcept {
        m_status = m_status ? status : m_status;
    }

    void FrameRenderer::begin() noexcept {
        WG_VERIFY(m_is_running, "Call FrameRenderer::begin_frame before the frame graph");
        m_system.swap_packets();
        m_system.apply_streaming(m_assets);
    }

    void FrameRenderer::apply() noexcept {
        WG_PROFILE_SCOPE("render apply");
        m_system.get_state().is_drawing    = true;
        rhi::CommandBuffer* const commands = &m_device.acquire_command_buffer(rhi::QueueType::Graphics, 0);
        m_uploader.publish(*commands);
        commands->close();
        check(m_device.submit({.queue = rhi::QueueType::Graphics, .command_buffers = {&commands, 1}}).status());

        m_graph.begin();
        check(m_system.begin_frame(m_graph));
        check(m_system.apply_packets(m_graph));
        m_upload_pass_count = m_graph.get_pass_count();
    }

    void FrameRenderer::prepare() noexcept {
        if (!m_scene) {
            return;
        }

        const auto& view = m_system.get_scene(m_scene).get_read_packet().get_view();
        if (view) {
            m_system.update_streaming({.scene = m_scene, .camera = view->camera, .height = m_target.height});
        }
    }

    void FrameRenderer::build() noexcept {
        WG_PROFILE_SCOPE("render build");
        const rdg::CompileDesc desc{.max_batch_count = m_desc.max_batch_count};
        if (!m_image) {
            const Status status = m_graph.compile(desc);
            m_is_compiled       = status.is_ok();
            check(status);
            return;
        }

        const rdg::TextureRef target = m_graph.import_texture(
            "window",
            m_image,
            {.before = rhi::ResourceState::Undefined, .after = rhi::ResourceState::Present}
        );
        const auto add_clear_pass = [&] {
            m_graph.add_pass(
                "clear window",
                [&](rdg::PassBuilder& pass) { pass.render_target(0, target, rhi::LoadOp::Clear); },
                [](rdg::PassContext&) {}
            );
        };

        if (!add_window_passes(target)) {
            add_clear_pass();
        }

#if WG_ENABLE_NON_RETAIL
        add_debug_ui(target);
#endif
        if (const Status status = m_graph.compile(desc); status) {
            m_is_compiled = true;
        } else {
            // The image must still be presented, and scenes regard their uploads as done.
            WG_LOG_ERROR(LOG_RENDER, "Cannot draw this frame: {}", status);
            m_graph.restore(m_upload_pass_count);
            add_clear_pass();
            const Status restored = m_graph.compile();
            m_is_compiled         = restored.is_ok();
            check(restored);
        }
    }

    Status FrameRenderer::add_window_passes(rdg::TextureRef target) noexcept {
        if (!m_scene) {
            return StatusCode::NotFound;
        }

        RenderScene& scene = m_system.get_scene(m_scene);
        const auto&  view  = scene.get_read_packet().get_view();
        if (!view) {
            return StatusCode::NotFound;
        }

        const Status status = m_system.get_renderer(m_renderer)
                                  .render({
                                      .graph             = m_graph,
                                      .scene             = scene,
                                      .target            = target,
                                      .camera            = view->camera,
                                      .time              = view->time,
                                      .post_process      = view->post_process,
                                      .color_table_blend = view->color_table_blend,
                                      .screen_effects    = scene.get_read_packet().get_screen_effects(),
                                      .camera_cut        = view->camera_cut,
                                  });
        if (!status) {
            WG_LOG_ERROR(LOG_RENDER, "Cannot draw the scene: {}", status);
        }

        return status;
    }

#if WG_ENABLE_NON_RETAIL
    void FrameRenderer::add_debug_ui(rdg::TextureRef target) noexcept {
        if (!m_debug_menu) {
            return;
        }

        const Status status = m_system.render_debug_ui(
            {.graph = m_graph, .target = target, .size = m_target, .quads = m_debug_menu->get_quads()}
        );
        if (!status && !m_has_debug_ui_failed) {
            WG_LOG_ERROR(LOG_RENDER, "Cannot draw the debug menu: {}", status);
        }

        m_has_debug_ui_failed = !status;
    }
#endif

    void FrameRenderer::record(u32 recording_slot) noexcept {
        const u32 count = m_graph.get_batch_count();
        for (u32 batch = m_next_batch.fetch_add(1); batch < count; batch = m_next_batch.fetch_add(1)) {
            WG_PROFILE_SCOPE("record batch");
            m_graph.record(batch, recording_slot);
        }
    }

    void FrameRenderer::submit() noexcept {
        WG_PROFILE_SCOPE("render submit");
        m_next_batch.store(0);
        check(m_uploader.flush(0));
        m_stats.is_drawn = static_cast<bool>(m_image);
        if (!m_is_compiled) {
            return;
        }

        m_stats.graph = m_graph.get_stats();
        if (!m_image) {
            check(m_graph.submit().status());
            return;
        }

        check(m_graph.submit({.swapchains = {&m_swapchain, 1}}).status());
        check(m_device.present({&m_swapchain, 1}));
    }

} // namespace wmoge::render
