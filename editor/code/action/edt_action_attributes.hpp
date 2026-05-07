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

#include "core/array_view.hpp"
#include "rtti/meta_data.hpp"

#include <string>
#include <vector>

namespace wmoge {

    class EdtRttiAttributeAction : public RttiAttributeBaseT<RttiAttributeType::Custom> {};

    class EdtRttiAttributeActionTitle : public RttiAttributeBaseStringT<RttiAttributeType::Custom> {};

    class EdtRttiAttributeActionHelp : public RttiAttributeBaseStringT<RttiAttributeType::Custom> {};

    class EdtRttiAttributeActionIcon : public RttiAttributeBaseStringT<RttiAttributeType::Custom> {};

    class EdtRttiAttributeActionMenu : public RttiAttributeBaseT<RttiAttributeType::Custom> {
    public:
        struct PATH {
            std::string menu;
            std::string section;
        };

        EdtRttiAttributeActionMenu(std::string_view menu_bar, std::string_view menu, std::string_view section) {
            m_menu_bar = menu_bar;
            m_menu_path.emplace_back(menu, section);
        }

        EdtRttiAttributeActionMenu(std::string_view menu_bar, std::string_view menu, std::string_view section, std::string_view sub_menu, std::string_view sub_section) {
            m_menu_bar = menu_bar;
            m_menu_path.emplace_back(menu, section);
            m_menu_path.emplace_back(sub_menu, sub_section);
        }

        [[nodiscard]] const std::string& get_menu_bar() const { return m_menu_bar; }
        [[nodiscard]] array_cview<PATH>  get_menu_path() const { return m_menu_path; }

    private:
        std::string       m_menu_bar;
        std::vector<PATH> m_menu_path;
    };

#define EdtRttiAction             make_ref<EdtRttiAttributeAction>().as<RttiAttribute>()
#define EdtRttiActionTitle(title) make_ref<EdtRttiAttributeActionTitle>(title).as<RttiAttribute>()
#define EdtRttiActionHelp(help)   make_ref<EdtRttiAttributeActionHelp>(help).as<RttiAttribute>()
#define EdtRttiActionIcon(icon)   make_ref<EdtRttiAttributeActionIcon>(icon).as<RttiAttribute>()
#define EdtRttiActionMenu(...)    make_ref<EdtRttiAttributeActionMenu>(__VA_ARGS__).as<RttiAttribute>()

}// namespace wmoge