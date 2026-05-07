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

#include "edt_panel_manager.hpp"

#include "core/log.hpp"
#include "ui/ui_window.hpp"

namespace wmoge {

    Ref<EdtPanel> EdtPanelManager::open_panel(Strid panel_type) {
        auto query = m_panel_types.find(panel_type);
        if (query == m_panel_types.end()) {
            WG_LOG_ERROR("no such panel type to open " << panel_type);
            return nullptr;
        }

        Ref<EdtPanel> panel = query->second->create_panel();
        if (!panel) {
            WG_LOG_ERROR("failed to create panel " << panel_type);
            return nullptr;
        }

        EdtPanelState state;
        state.panel = panel;
        state.key   = panel->get_unique_key();
        state.ui    = panel->build_ui();

        m_panels.push_back(std::move(state));
        m_on_updated.emit();

        WG_LOG_INFO("open new panel " << panel->get_unique_key());
        return panel;
    }

    void EdtPanelManager::register_panel_type(Ref<EdtPanelType> type) {
        m_panel_types[type->get_name()] = type;
    }

    void EdtPanelManager::init_panel_types() {
        for (const auto& panel_type : m_panel_types) {
            panel_type.second->init(this);
        }
    }

    void EdtPanelManager::load_markups(AssetManager* asset_mamanger) {
        for (const auto& panel_type : m_panel_types) {
            panel_type.second->load_markup(asset_mamanger);
        }
    }

    void EdtPanelManager::bind_common_actions(EdtActions* actions) {
        for (const auto& panel_type : m_panel_types) {
            panel_type.second->bind_common_actions(actions);
        }
    }

    void EdtPanelManager::register_actions(EdtActionManager* service) {
        for (const auto& panel_type : m_panel_types) {
            panel_type.second->register_actions(service);
        }
    }

    void EdtPanelManager::register_menus(EdtMenuBarManager* service) {
        for (const auto& panel_type : m_panel_types) {
            panel_type.second->register_menu(service);
        }
    }

    void EdtPanelManager::update() {
        for (auto iter = m_panels.begin(); iter != m_panels.end();) {
            if (!iter->ui) {
                iter = m_panels.erase(iter);
                continue;
            }
            if (iter->ui->type == UiElementType::DockWindow) {
                UiDockWindow* window = static_cast<UiDockWindow*>(iter->ui.get());
                if (!window->is_open) {
                    iter = m_panels.erase(iter);
                    continue;
                }
            }
            ++iter;
        }
    }

}// namespace wmoge