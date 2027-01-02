// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_ui/debug_menu.hpp>
#include <wmoge/debug_ui/debug_ui_services.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_desc.hpp>

#if WG_ENABLE_NON_RETAIL
namespace wmoge::test_panel {

    WG_TWEAKABLE(u32, ENEMY_COUNT, 4, 0, 20);

    /** @brief Adds a panel if the program has a menu. */
    class PanelDebugUi {
    public:
        explicit PanelDebugUi(debug_ui::DebugMenu* menu) noexcept
            : m_menu(menu) {}

        Status initialize() noexcept {
            return m_menu ? m_menu->add_panel("Plugins/Test", *this) : Status(StatusCode::Ok);
        }

        void shutdown() noexcept {
            if (m_menu) {
                m_menu->remove_panels(*this);
            }
        }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept { panel.tweakable(ENEMY_COUNT); }

    private:
        debug_ui::DebugMenu* m_menu;
    };

} // namespace wmoge::test_panel

template<>
struct wmoge::di::ServiceTraits<wmoge::test_panel::PanelDebugUi> {
    static constexpr StringView NAME = "test_panel.debug_ui";
};
#endif

namespace wmoge::test_panel {

    namespace {

        Status register_services([[maybe_unused]] plugin::PluginContext& context) {
#if WG_ENABLE_NON_RETAIL
            context.services().bind<PanelDebugUi>().to_self().with<di::Maybe<debug_ui::DebugMenu>>().lifecycle();
            context.services().require<PanelDebugUi>();
#endif
            return StatusCode::Ok;
        }

    } // namespace

} // namespace wmoge::test_panel

WG_PLUGIN(test_panel, .register_services = &wmoge::test_panel::register_services);
