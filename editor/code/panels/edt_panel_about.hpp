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

#include "panel/edt_panel.hpp"
#include "panel/edt_panel_type.hpp"
#include "ui/ui_markup.hpp"

namespace wmoge {

    /**
     * @class EdtPanelTypeAbout
     * @brief Type of panel to show help->about info
     */
    class EdtPanelTypeAbout final : public EdtPanelType {
    public:
        EdtPanelTypeAbout() = default;

        void          init(EdtPanelManager* owner) override;
        void          load_markup(AssetManager* asset_mamanger) override;
        void          bind_common_actions(EdtActions* actions) override;
        void          register_actions(EdtActionManager* service) override {}
        void          register_menu(EdtMenuBarManager* service) override {}
        Strid         get_name() override;
        Ref<EdtPanel> create_panel() override;

        [[nodiscard]] const Ref<UiMarkup>& get_markup() const { return m_markup; }

    private:
        Ref<UiMarkup>    m_markup = nullptr;
        EdtPanelManager* m_owner  = nullptr;
    };

    /**
     * @class EdtPanelAbout
     * @brief Panel with help->about info
     */
    class EdtPanelAbout final : public EdtPanel {
    public:
        EdtPanelAbout(EdtPanelTypeAbout* type);

        Strid          get_unique_key() override;
        Ref<UiElement> build_ui() override;

    private:
        EdtPanelTypeAbout* m_type = nullptr;
    };

}// namespace wmoge