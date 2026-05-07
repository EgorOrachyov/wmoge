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
#include "core/ref.hpp"
#include "core/string_id.hpp"
#include "rtti/traits.hpp"

#include <vector>

namespace wmoge {

    /** @brief Base class for menu item */
    class EdtMenuItem : public RttiObject {
    public:
        WG_RTTI_CLASS(EdtMenuItem, RttiObject)

        EdtMenuItem() = default;

        void                             set_name(std::string name) { m_name = std::move(name); }
        [[nodiscard]] const std::string& get_name() const { return m_name; }

    private:
        std::string m_name;
    };

    WG_RTTI_CLASS_BEGIN(EdtMenuItem) {
        WG_RTTI_FACTORY();
    }
    WG_RTTI_END;

    /** @brief Menu item which holds action */
    class EdtMenuAction final : public EdtMenuItem {
    public:
        WG_RTTI_CLASS(EdtMenuAction, EdtMenuItem)

        EdtMenuAction() = default;

        void                                set_action(Ref<EdtAction> action) { m_action = std::move(action); }
        [[nodiscard]] const Ref<EdtAction>& get_action() const { return m_action; }

    private:
        Ref<EdtAction> m_action;
    };

    WG_RTTI_CLASS_BEGIN(EdtMenuAction) {
        WG_RTTI_FACTORY();
    }
    WG_RTTI_END;

    /** @brief Menu section */
    class EdtMenuSection final : public EdtMenuItem {
    public:
        WG_RTTI_CLASS(EdtMenuSection, EdtMenuItem)

        EdtMenuSection() = default;

        [[nodiscard]] Ref<EdtMenuItem>              find_item(const std::string& item_name);
        void                                        add_item(Ref<EdtMenuItem> item) { m_items.push_back(item); }
        [[nodiscard]] array_cview<Ref<EdtMenuItem>> get_items() const { return m_items; }

    private:
        std::vector<Ref<EdtMenuItem>> m_items;
    };

    WG_RTTI_CLASS_BEGIN(EdtMenuSection) {
        WG_RTTI_FACTORY();
    }
    WG_RTTI_END;

    /** @brief Menu which can be root element or sub-menu in a section */
    class EdtMenu final : public EdtMenuItem {
    public:
        WG_RTTI_CLASS(EdtMenu, EdtMenuItem)

        EdtMenu() = default;

        [[nodiscard]] Ref<EdtMenuSection>              get_or_add_section(const std::string& section_name);
        [[nodiscard]] Ref<EdtMenu>                     get_or_add_menu(const std::string& section_name, const std::string& menu_name);
        [[nodiscard]] array_cview<Ref<EdtMenuSection>> get_sections() const { return m_sections; }

    private:
        std::vector<Ref<EdtMenuSection>> m_sections;
    };

    WG_RTTI_CLASS_BEGIN(EdtMenu) {
        WG_RTTI_FACTORY();
    }
    WG_RTTI_END;

    class EdtMenuBar final : public EdtMenuItem {
    public:
        WG_RTTI_CLASS(EdtMenuBar, EdtMenuItem)

        EdtMenuBar() = default;

        [[nodiscard]] Ref<EdtMenu>              get_or_add_menu(const std::string& menu_name);
        [[nodiscard]] array_cview<Ref<EdtMenu>> get_menus() const { return m_menus; }

    private:
        std::vector<Ref<EdtMenu>> m_menus;
    };

    WG_RTTI_CLASS_BEGIN(EdtMenuBar) {
        WG_RTTI_FACTORY();
    }
    WG_RTTI_END;

}// namespace wmoge