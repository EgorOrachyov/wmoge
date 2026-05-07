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

#include "edt_main_window.hpp"

#include "asset/asset_manager.hpp"
#include "control/edt_menu_manager.hpp"
#include "icon/edt_icon_manager.hpp"
#include "panel/edt_panel_manager.hpp"
#include "platform/window.hpp"
#include "ui/ui_containers.hpp"
#include "ui/ui_controls.hpp"
#include "ui/ui_manager.hpp"
#include "ui/ui_markup.hpp"

namespace wmoge {

    EdtMainWindow::EdtMainWindow(Window* window, EdtMenuBarManager* menu_bar_manager, EdtPanelManager* panel_manager, EdtIconManager* icon_manager)
        : m_platform_window(window),
          m_menu_bar_manager(menu_bar_manager),
          m_panel_manager(panel_manager),
          m_icon_manager(icon_manager) {

        m_menu_bar_manager->get_on_updated().bind([this]() {
            m_need_menu_bar_update = true;
        });

        m_panel_manager->get_on_updated().bind([this]() {
            m_need_panels_update = true;
        });
    }

    void EdtMainWindow::load_markup(AssetManager* asset_manager) {
        auto markup = asset_manager->load_wait("editor/views/main_window.uixml").cast<UiMarkup>();

        m_ui_window  = markup->make_elements().cast<UiMainWindow>();
        m_dock_space = m_ui_window->children[0].cast<UiDockSpace>();
    }

    void EdtMainWindow::update() {
        build_window();
    }

    void EdtMainWindow::show(UiManager* ui) {
        ui->set_main_window(m_ui_window);
        m_platform_window->maximize();
    }

    void EdtMainWindow::fullscreen() {
        m_need_toggle_fullscreen = true;
    }

    void EdtMainWindow::process_pending_actions() {
        if (m_need_toggle_fullscreen) {
            m_platform_window->fullscreen();
            m_need_toggle_fullscreen = false;
        }
    }

    void EdtMainWindow::build_window() {
        if (m_need_menu_bar_update) {
            m_ui_window->menu_bar->children.clear();
            build_menu_bar(m_ui_window->menu_bar);
            m_need_menu_bar_update = false;
        }
        if (m_need_panels_update) {
            m_dock_space->children.clear();
            build_panels(*m_dock_space);
            m_need_panels_update = false;
        }
    }

    void EdtMainWindow::build_menu_bar(const Ref<UiMenuBar>& menu_bar) {
        auto root_menus = m_menu_bar_manager->get_menus();

        for (const EdtMenuBarMenuPtr& root_menu : root_menus) {
            Ref<UiMenu> ui_root_menu;
            build_menu_bar_menu(ui_root_menu, *root_menu, true);
            menu_bar->children.push_back(ui_root_menu);
        }
    }

    void EdtMainWindow::build_menu_bar_menu(Ref<UiMenu>& ui_menu, const EdtMenuBarMenu& edt_menu, bool is_root) {
        auto pad_title = [&](std::string title) {
            if (title.length() < m_menu_title_padding) {
                const std::size_t to_pad = m_menu_title_padding - title.length();
                title.append(to_pad, ' ');
            }
            return std::move(title);
        };

        ui_menu       = make_ref<UiMenu>();
        ui_menu->tag  = edt_menu.name;
        ui_menu->name = is_root ? edt_menu.title : pad_title(edt_menu.title);

        for (const EdtMenuBarMenuSectionPtr& section : edt_menu.sections) {
            if (section->items.empty()) {
                continue;
            }

            if (section->title.empty()) {
                auto ui_separator       = make_ref<UiSeparator>();
                ui_separator->tag       = section->name;
                ui_separator->sub_style = "separator";
                ui_menu->children.push_back(ui_separator);
            } else {
                auto ui_separator       = make_ref<UiSeparatorText>();
                ui_separator->tag       = section->name;
                ui_separator->label     = section->title;
                ui_separator->sub_style = "separator";
                ui_menu->children.push_back(ui_separator);
            }

            for (const EdtMenuBarMenuItem& item : section->items) {
                if (item.sub_menu) {
                    Ref<UiMenu> ui_sub_menu;
                    build_menu_bar_menu(ui_sub_menu, *item.sub_menu);
                    ui_menu->children.push_back(ui_sub_menu);
                } else if (item.action) {
                    Ref<UiSelectable>    ui_item      = make_ref<UiSelectable>();
                    EdtActionState       action_state = EdtActionState::Ready;//= item.action->get_state();
                    const EdtActionDesc& action_desc  = item.action->get_desc();
                    ui_item->tag                      = action_desc.name;
                    ui_item->label                    = pad_title(action_desc.title);
                    ui_item->icon                     = m_icon_manager->find_icon(action_desc.icon);
                    ui_item->icon_size                = Vec2f{1.0f, 1.0f} * m_menu_icons_scale;
                    ui_item->selected                 = action_state == EdtActionState::Selected;
                    ui_item->disabled                 = action_state == EdtActionState::Disabled;
                    ui_item->on_click                 = [a = item.action]() {
                        //a->on_execute().emit(array_cview<std::string>());
                    };
                    ui_menu->children.push_back(ui_item);
                }
            }
        }
    }

    void EdtMainWindow::build_panels(UiDockSpace& dock_space) {
        auto panels = m_panel_manager->get_panels();

        for (const auto& panel_state : panels) {
            if (!panel_state.ui) {
                continue;
            }
            if (panel_state.ui->type == UiElementType::DockWindow) {
                dock_space.children.push_back(panel_state.ui);
            }
        }
    }

}// namespace wmoge