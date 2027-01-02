// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/rhi/swapchain.hpp>

#include <atomic>

namespace wmoge::asset {
    class AssetSystem;
} // namespace wmoge::asset

#if WG_ENABLE_NON_RETAIL
namespace wmoge::debug_ui {
    class DebugMenu;
} // namespace wmoge::debug_ui
#endif

namespace wmoge::jobs {
    class JobRegistry;
} // namespace wmoge::jobs

namespace wmoge::rhi {
    class Device;
    class Uploader;
} // namespace wmoge::rhi

namespace wmoge::render {

    class RenderSystem;

    /** @brief Startup parameters of FrameRenderer. */
    struct FrameRendererDesc {
        u32 max_recording_threads = 32; ///< At most DeviceDesc::recording_slot_count.

        /// Parts of a frame that threads record. Less than DeviceDesc::max_command_buffers, because one thread may
        /// record all of them after the uploads.
        u32 max_batch_count = 16;
    };

    /** @brief Times and sizes of the last frame. */
    struct FrameRendererStats {
        rdg::RenderGraphStats graph;
        bool                  is_drawn = false; ///< False while the window is hidden.
    };

    /**
     * @brief Draws the packets of the previous frame as jobs, while simulation fills the next ones.
     *
     * Registers `render_begin`, `render_apply`, `render_prepare`, `render_build`, `render_record` and `render_submit`.
     * A program calls begin_frame, runs the frame graph, then calls end_frame.
     *
     * @par Thread safety
     * Use from the main thread, outside of the frame graph.
     */
    class FrameRenderer {
    public:
        WG_ENGINE_API FrameRenderer(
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
        ) noexcept;
        ~FrameRenderer() { shutdown(); }

        FrameRenderer(const FrameRenderer&)            = delete;
        FrameRenderer& operator=(const FrameRenderer&) = delete;

        /** @brief Register the jobs. */
        WG_ENGINE_API Status initialize(const FrameRendererDesc& desc) noexcept;
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Draw into a window with a renderer of this name. The swapchain must outlive the next close_window. */
        WG_ENGINE_API Status open_window(rhi::SwapchainHandle swapchain, StringId renderer) noexcept;
        WG_ENGINE_API void close_window() noexcept;

        /** @brief Select the scene in the window. Null shows a black image. Call it before destroying the scene. */
        void set_scene(SceneHandle scene) noexcept { m_scene = scene; }
        [[nodiscard]] SceneHandle get_scene() const noexcept { return m_scene; }

        /**
         * @brief Wait for the GPU and get the image of the window. The size is its content in pixels.
         * Nothing is drawn while it is zero. After a failure, call only end_frame.
         */
        WG_ENGINE_API Status begin_frame(u32 window_width, u32 window_height) noexcept;

        /** @brief Return the first failure of the frame. */
        WG_ENGINE_API Status end_frame() noexcept;

        [[nodiscard]] const FrameRendererStats& get_stats() const noexcept { return m_stats; }

    private:
        Status acquire(u32 width, u32 height) noexcept;
        void begin() noexcept;
        void apply() noexcept;
        void prepare() noexcept;
        void build() noexcept;
        Status add_window_passes(rdg::TextureRef target) noexcept;
#if WG_ENABLE_NON_RETAIL
        void add_debug_ui(rdg::TextureRef target) noexcept;
#endif
        void record(u32 recording_slot) noexcept;
        void submit() noexcept;

        /** @brief Keep the first failure. */
        void check(Status status) noexcept;

    private:
        rhi::Device&        m_device;
        rhi::Uploader&      m_uploader;
        RenderSystem&       m_system;
        asset::AssetSystem& m_assets;
        jobs::JobRegistry&  m_frame_jobs;
        rdg::RenderGraph    m_graph;
        FrameRendererDesc   m_desc;

        rhi::SwapchainHandle m_swapchain;
        RendererHandle       m_renderer;
        SceneHandle          m_scene;
        RenderTarget         m_target;
        u32                  m_window_width  = 0; ///< Size given to the swapchain.
        u32                  m_window_height = 0;
        bool                 m_is_outdated   = false;

        rhi::TextureHandle m_image; ///< Null if nothing is drawn in this frame.
        std::atomic<u32>   m_next_batch{0};
        u32                m_upload_pass_count = 0; ///< At the start of the graph. They always run.
        bool               m_is_compiled       = false;
#if WG_ENABLE_NON_RETAIL
        debug_ui::DebugMenu* m_debug_menu;
        bool                 m_has_debug_ui_failed = false; ///< Reported already.
#endif
        bool               m_is_running = false; ///< Between begin_frame and end_frame.
        Status             m_status;
        FrameRendererStats m_stats;
    };

} // namespace wmoge::render
