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
#include "core/flat_map.hpp"
#include "core/signal.hpp"
#include "panel/edt_panel.hpp"
#include "panel/edt_panel_type.hpp"
#include "ui/ui_element.hpp"

namespace wmoge {

    class AssetManager;
    class EdtActionManager;
    class EdtMenuBarManager;

    /** @brief Runtime state of created panel */
    struct EdtPanelState {
        Ref<EdtPanel>  panel;
        Ref<UiElement> ui;
        Strid          key;
    };

    /**
     * @class EdtPanelManager
     * @brief Editor manager to register, create, and update state of panels for ui display
     */
    class EdtPanelManager {
    public:
        EdtPanelManager() = default;

        Ref<EdtPanel> open_panel(Strid panel_type);
        void          register_panel_type(Ref<EdtPanelType> type);
        void          init_panel_types();
        void          load_markups(AssetManager* asset_mamanger);
        void          bind_common_actions(EdtActions* actions);
        void          register_actions(EdtActionManager* service);
        void          register_menus(EdtMenuBarManager* service);
        void          update();

        [[nodiscard]] array_cview<EdtPanelState> get_panels() const { return m_panels; }
        [[nodiscard]] Signal<>&                  get_on_updated() { return m_on_updated; }

    private:
        flat_map<Strid, Ref<EdtPanelType>> m_panel_types;
        std::vector<EdtPanelState>         m_panels;
        Signal<>                           m_on_updated;
    };

}// namespace wmoge