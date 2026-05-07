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

#pragma once

#include "action/edt_action.hpp"
#include "control/edt_menu.hpp"
#include "core/array_view.hpp"
#include "core/flat_map.hpp"
#include "core/signal.hpp"

#include <memory>
#include <vector>

namespace wmoge {

    struct EdtMenuBarMenu;
    struct EdtMenuBarMenuSection;
    struct EdtMenuBarMenuItem;

    using EdtMenuBarMenuPtr        = std::unique_ptr<EdtMenuBarMenu>;
    using EdtMenuBarMenuSectionPtr = std::unique_ptr<EdtMenuBarMenuSection>;

    /** @brief Menu section item which could be either action or sub-menu */
    struct EdtMenuBarMenuItem {
        EdtMenuBarMenuPtr sub_menu;
        Ref<EdtAction>    action;
    };

    /** @brief Menu named section which stores items */
    struct EdtMenuBarMenuSection {
        Strid                           name;
        std::string                     title;
        std::vector<EdtMenuBarMenuItem> items;
    };

    /** @brief Menu of items organized into sections */
    struct EdtMenuBarMenu {
        Strid                                 name;
        std::string                           title;
        std::vector<EdtMenuBarMenuSectionPtr> sections;
    };

    /**
     * @class EdtMenuBarManager
     * @brief Manager to automate management of window menu bar without ui specific code
     */
    class EdtMenuBarManager {
    public:
        EdtMenuBarManager() = default;

        void add_menu(const std::string& path, Strid name, std::string title);
        void add_section(const std::string& path, Strid name, std::string title);
        void add_item(const std::string& path, const Ref<EdtAction>& action);
        void clear();

        [[nodiscard]] array_cview<EdtMenuBarMenuPtr> get_menus() const { return m_menus; }
        [[nodiscard]] Signal<>&                      get_on_updated() { return m_on_updated; }

    private:
        std::vector<EdtMenuBarMenuPtr>                m_menus;
        flat_map<std::string, EdtMenuBarMenu*>        m_map_menu;
        flat_map<std::string, EdtMenuBarMenuSection*> m_map_section;
        Signal<>                                      m_on_updated;
    };

}// namespace wmoge