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

#include "edt_menu.hpp"

#include <algorithm>

namespace wmoge {

    Ref<EdtMenuItem> EdtMenuSection::find_item(const std::string& item_name) {
        auto iter = std::find_if(m_items.begin(), m_items.end(), [&](const Ref<EdtMenuItem>& item) {
            return item && item->get_name() == item_name;
        });

        return iter != m_items.end() ? *iter : nullptr;
    }

    Ref<EdtMenuSection> EdtMenu::get_or_add_section(const std::string& section_name) {
        auto iter = std::find_if(m_sections.begin(), m_sections.end(), [&](const Ref<EdtMenuSection>& section) {
            return section && section->get_name() == section_name;
        });

        if (iter != m_sections.end()) {
            return *iter;
        }

        Ref<EdtMenuSection> section = make_ref<EdtMenuSection>();
        section->set_name(section_name);
        m_sections.push_back(section);
        return section;
    }

    Ref<EdtMenu> EdtMenu::get_or_add_menu(const std::string& section_name, const std::string& menu_name) {
        Ref<EdtMenuSection> section = get_or_add_section(section_name);
        Ref<EdtMenuItem>    item    = section->find_item(menu_name);

        if (item && item->is_type_of(EdtMenu::get_class_static())) {
            return item.cast<EdtMenu>();
        }

        Ref<EdtMenu> menu = make_ref<EdtMenu>();
        menu->set_name(menu_name);
        section->add_item(menu);
        return menu;
    }

    Ref<EdtMenu> EdtMenuBar::get_or_add_menu(const std::string& menu_name) {
        auto iter = std::find_if(m_menus.begin(), m_menus.end(), [&](const Ref<EdtMenu>& menu) {
            return menu && menu->get_name() == menu_name;
        });

        if (iter != m_menus.end()) {
            return *iter;
        }

        Ref<EdtMenu> menu = make_ref<EdtMenu>();
        menu->set_name(menu_name);
        m_menus.push_back(menu);
        return menu;
    }

}// namespace wmoge