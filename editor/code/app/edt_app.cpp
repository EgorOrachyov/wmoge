/**********************************************************************************/
/* Wmoge game engine                                                              */
/* Available at github https://github.com/EgorOrachyov/wmoge                      */
/**********************************************************************************/
/* MIT License                                                                    */
/*                                                                                */
/* Copyright (c) 2023 Egor Orachyov                                               */
/*                                                                                */
/* Permission is hereby granted, free of charge, to any person obtaining a copy   */
/* of this software and associated documentation files (the "Software"), to deal  */
/* in the Software without restriction, including without limitation the rights   */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell      */
/* copies of the Software, and to permit persons to whom the Software is          */
/* furnished to do so, subject to the following conditions:                       */
/*                                                                                */
/* The above copyright notice and this permission notice shall be included in all */
/* copies or substantial portions of the Software.                                */
/*                                                                                */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR     */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,       */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE    */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER         */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,  */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE  */
/* SOFTWARE.                                                                      */
/**********************************************************************************/

#include "edt_app.hpp"

#include "app/engine_signals.hpp"
#include "asset/asset_manager.hpp"
#include "core/ioc_container.hpp"
#include "platform/window.hpp"
#include "platform/window_manager.hpp"
#include "plugin/plugin_manager.hpp"

#include "action/edt_action_manager.hpp"
#include "action/edt_actions.hpp"
#include "app/edt_cfg.hpp"
#include "app/edt_editor.hpp"
#include "control/edt_menu_manager.hpp"
#include "icon/edt_icon_manager.hpp"
#include "notifications/edt_notification_manager.hpp"
#include "panel/edt_panel_manager.hpp"
#include "style/edt_style_manager.hpp"
#include "window/edt_main_window.hpp"

namespace wmoge {

    static void bind_globals(IocContainer* ioc) {
        ioc->bind_by_ioc<EdtEditor>();
        ioc->bind<EdtActionManager>();
        ioc->bind<EdtIconManager>();
        ioc->bind<EdtMenuBarManager>();
        ioc->bind<EdtPanelManager>();
        ioc->bind<EdtActions>();
        ioc->bind<EdtCfg>();

        ioc->bind_by_factory<EdtMainWindow>([ioc]() {
            return std::make_shared<EdtMainWindow>(
                    ioc->resolve_value<WindowManager>()->get_primary_window().get(),
                    ioc->resolve_value<EdtMenuBarManager>(),
                    ioc->resolve_value<EdtPanelManager>(),
                    ioc->resolve_value<EdtIconManager>());
        });
    }

    static void unbind_globals(IocContainer* ioc) {
        ioc->unbind<EdtActions>();
        ioc->unbind<EdtMainWindow>();
        ioc->unbind<EdtPanelManager>();
        ioc->unbind<EdtMenuBarManager>();
        ioc->unbind<EdtIconManager>();
        ioc->unbind<EdtActionManager>();
        ioc->unbind<EdtCfg>();
        ioc->unbind<EdtEditor>();
    }

    static void bind_rtti(IocContainer* ioc) {
        ioc->resolve_value<RttiTypeStorage>();
        rtti_type<EdtActionContext>();
        rtti_type<EdtActionDesc>();
        rtti_type<EdtAction>();
        rtti_type<EdtMenuItem>();
        rtti_type<EdtMenuAction>();
        rtti_type<EdtMenuSection>();
        rtti_type<EdtMenu>();
        rtti_type<EdtMenuBar>();
    }

    EdtApplication::EdtApplication(EdtApplicationConfig& config)
        : EngineApplication(*config.app_config),
          m_editor_config(config) {
        bind_globals(m_config.ioc);
        bind_rtti(m_config.ioc);

        PluginManager* plugin_manager = m_config.ioc->resolve_value<PluginManager>();
        plugin_manager->add(m_editor_config.plugins);

        m_editor = m_config.ioc->resolve_value<EdtEditor>();

        EngineSignals* signals = m_engine_config.signals;
        signals->update.bind([this]() {
            m_editor->update();
        });
    }

    Status EdtApplication::on_init() {
        WG_CHECKED(EngineApplication::on_init());
        WG_CHECKED(m_editor->init());

        m_editor_config.game_plugin->on_register(m_config.ioc);
        m_editor_config.game_plugin->on_init();

        return WG_OK;
    }

    Status EdtApplication::on_shutdown() {
        m_editor_config.game_plugin->on_shutdown();

        WG_CHECKED(m_editor->shutdown());
        unbind_globals(m_config.ioc);
        WG_CHECKED(EngineApplication::on_shutdown());
        return WG_OK;
    }

}// namespace wmoge