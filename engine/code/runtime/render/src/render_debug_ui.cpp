// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/core/config.hpp>
#include <wmoge/render/render_services.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/debug_ui/debug_ui_services.hpp>
    #include <wmoge/di/service_registry.hpp>
    #include <wmoge/render/frame_renderer.hpp>
    #include <wmoge/rhi/device.hpp>
    #include <wmoge/rhi/rhi_services.hpp>

namespace wmoge::render {

    /** @brief Shows the memory and the work of the GPU. */
    class GpuDebugUi {
    public:
        GpuDebugUi(debug_ui::DebugMenu& menu, const rhi::Device& device, const FrameRenderer& renderer) noexcept
            : m_menu(menu),
              m_device(device),
              m_renderer(renderer) {}

        Status initialize() noexcept { return m_menu.add_panel("GPU", *this); }
        void shutdown() noexcept { m_menu.remove_panels(*this); }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            const rhi::DeviceStats stats = m_device.get_stats();
            u64                    used  = 0;
            for (const u64 size : stats.memory.used) {
                used += size;
            }

            panel.heading("Memory");
            panel.value("Used", "{:.0f} of {:.0f} MiB", to_mebibytes(used), to_mebibytes(stats.memory.budget));
            panel.value("Data of one frame", "{:.2f} MiB", to_mebibytes(stats.frame_data_used));
            panel.value("Textures in the table", stats.sampled_textures);

            panel.heading("Commands");
            panel.value("Draws", stats.commands.draws);
            panel.value("Dispatches", stats.commands.dispatches);
            panel.value("Copies", stats.commands.copies);
            panel.value("Barriers", stats.commands.barriers);

            const rdg::RenderGraphStats& graph = m_renderer.get_stats().graph;
            panel.heading("Render graph");
            panel.value("Passes", "{}, {} removed", graph.pass_count, graph.removed_pass_count);
            panel.value("Temporary textures", "{}, {} shared", graph.texture_count, graph.reused_texture_count);
            panel.value("Temporary memory", "{:.0f} MiB", to_mebibytes(graph.pool_memory));
        }

    private:
        [[nodiscard]] static f64 to_mebibytes(u64 size) noexcept { return static_cast<f64>(size) / (1024.0 * 1024.0); }

    private:
        debug_ui::DebugMenu& m_menu;
        const rhi::Device&   m_device;
        const FrameRenderer& m_renderer;
    };

} // namespace wmoge::render

template<>
struct wmoge::di::ServiceTraits<wmoge::render::GpuDebugUi> {
    static constexpr StringView NAME = "render.debug_ui";
};

namespace wmoge::render {

    void register_debug_ui(di::ServiceRegistry& registry) {
        registry.bind<GpuDebugUi>().to_self().with<debug_ui::DebugMenu, rhi::Device, FrameRenderer>().lifecycle();
        registry.require<GpuDebugUi>();
    }

} // namespace wmoge::render

#endif
