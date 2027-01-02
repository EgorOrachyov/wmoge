// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_services.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/asset/asset_system.hpp>
    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/debug_ui/debug_ui_services.hpp>
    #include <wmoge/di/service_registry.hpp>
    #include <wmoge/io/async_io.hpp>
    #include <wmoge/io/io_services.hpp>

    #include <algorithm>

namespace wmoge::asset {

    /** @brief Shows what is loaded and how busy the files are. */
    class AssetDebugUi {
    public:
        AssetDebugUi(debug_ui::DebugMenu& menu, const AssetSystem& assets, const io::AsyncIo& async_io) noexcept
            : m_menu(menu),
              m_assets(assets),
              m_async_io(async_io) {}

        Status initialize() noexcept { return m_menu.add_panel("Assets", *this); }
        void shutdown() noexcept { m_menu.remove_panels(*this); }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            const AssetStats assets = m_assets.get_stats();
            panel.heading("Assets");
            panel.value("Memory", "{:.1f} MiB", to_mebibytes(assets.memory_size));
            panel.value("Being loaded", "{:.1f} MiB", to_mebibytes(assets.staging_size));
            panel.value("Loaded", assets.loaded_count);
            panel.value("Released", assets.released_count);
            panel.value("Loading", assets.active_loads);
            panel.value("Waiting", assets.waiting_loads);

            const io::AsyncIoStats files = m_async_io.get_stats();
            panel.heading("Files since the start");
            panel.value("Read", "{:.1f} MiB", to_mebibytes(files.bytes_read));
            panel.value("Written", "{:.1f} MiB", to_mebibytes(files.bytes_written));
            panel.value("Threads busy", "{:.0f}%", files.thread_utilization * 100.0);
            for (usize i = 0; i < io::PRIORITY_COUNT; ++i) {
                const io::PriorityStats& priority = files.priorities[i];
                const f64                count    = static_cast<f64>(std::max<u64>(priority.request_count, 1));
                panel.heading(PRIORITY_NAMES[i]);
                panel.value("Requests", "{}, {} waiting", priority.request_count, priority.queue_depth);
                panel.value(
                    "Latency",
                    "{:.2f} ms, at most {:.2f} ms",
                    platform::to_seconds(priority.latency) * 1'000.0 / count,
                    platform::to_seconds(priority.max_latency) * 1'000.0
                );
            }
        }

    private:
        static constexpr StringView PRIORITY_NAMES[io::PRIORITY_COUNT] =
            {"High priority", "Normal priority", "Low priority"};

        [[nodiscard]] static f64 to_mebibytes(u64 size) noexcept { return static_cast<f64>(size) / (1024.0 * 1024.0); }

    private:
        debug_ui::DebugMenu& m_menu;
        const AssetSystem&   m_assets;
        const io::AsyncIo&   m_async_io;
    };

} // namespace wmoge::asset

template<>
struct wmoge::di::ServiceTraits<wmoge::asset::AssetDebugUi> {
    static constexpr StringView NAME = "asset.debug_ui";
};

namespace wmoge::asset {

    void register_debug_ui(di::ServiceRegistry& registry) {
        registry.bind<AssetDebugUi>().to_self().with<debug_ui::DebugMenu, AssetSystem, io::AsyncIo>().lifecycle();
        registry.require<AssetDebugUi>();
    }

} // namespace wmoge::asset

#endif
