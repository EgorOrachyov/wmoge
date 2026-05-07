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

#include "edt_menu_manager.hpp"

namespace wmoge {

    void EdtMenuBarManager::add_menu(const std::string& path, Strid name, std::string title) {
        const std::string path_to_menu = path.empty() ? name.str() : path + "|" + name.str();
        if (m_map_menu.find(path_to_menu) != m_map_menu.end()) {
            return;
        }

        EdtMenuBarMenuPtr menu     = std::make_unique<EdtMenuBarMenu>();
        EdtMenuBarMenu*   menu_ptr = menu.get();
        menu->name                 = name;
        menu->title                = title;

        if (path.empty()) {
            m_menus.push_back(std::move(menu));
            m_map_menu[path_to_menu] = menu_ptr;
            m_on_updated.emit();
            return;
        }

        auto section = m_map_section.find(path);
        if (section == m_map_section.end()) {
            return;
        }

        EdtMenuBarMenuItem item;
        item.sub_menu = std::move(menu);
        section->second->items.push_back(std::move(item));
        m_map_menu[path_to_menu] = menu_ptr;
        m_on_updated.emit();
    }

    void EdtMenuBarManager::add_section(const std::string& path, Strid name, std::string title) {
        std::string path_to_section = path + ":" + name.str();
        if (m_map_section.find(path_to_section) != m_map_section.end()) {
            return;
        }

        EdtMenuBarMenuSectionPtr section     = std::make_unique<EdtMenuBarMenuSection>();
        EdtMenuBarMenuSection*   section_ptr = section.get();
        section->name                        = name;
        section->title                       = title;

        auto menu = m_map_menu.find(path);
        if (menu == m_map_menu.end()) {
            return;
        }

        menu->second->sections.push_back(std::move(section));
        m_map_section[path_to_section] = section_ptr;
        m_on_updated.emit();
    }

    void EdtMenuBarManager::add_item(const std::string& path, const Ref<EdtAction>& action) {
        if (!action) {
            WG_LOG_ERROR("passed null action to add to " << path);
            return;
        }

        auto section = m_map_section.find(path);
        if (section == m_map_section.end()) {
            return;
        }

        EdtMenuBarMenuItem item;
        item.action = action;
        section->second->items.push_back(std::move(item));
        m_on_updated.emit();
    }

    void EdtMenuBarManager::clear() {
        m_menus.clear();
        m_on_updated.emit();
    }

}// namespace wmoge