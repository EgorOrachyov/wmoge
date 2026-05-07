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

#include "ui/ui_window.hpp"

namespace wmoge {

    class Window;
    class UiManager;
    class AssetManager;
    class EdtMenuBarManager;
    class EdtPanelManager;
    class EdtIconManager;
    struct EdtMenuBarMenu;

    /**
     * @class EdtMainWindow
     * @brief Represents main editor window, manages its ui and child panels attachment
     */
    class EdtMainWindow {
    public:
        EdtMainWindow(Window*            window,
                      EdtMenuBarManager* menu_bar_manager,
                      EdtPanelManager*   panel_manager,
                      EdtIconManager*    icon_manager);

        void load_markup(AssetManager* asset_manager);
        void update();
        void show(UiManager* ui);
        void fullscreen();
        void process_pending_actions();

        void set_menu_title_padding(int v) { m_menu_title_padding = v; }
        void set_menu_icons_scale(float v) { m_menu_icons_scale = v; }

    private:
        void build_window();
        void build_menu_bar(const Ref<UiMenuBar>& menu_bar);
        void build_menu_bar_menu(Ref<UiMenu>& ui_menu, const EdtMenuBarMenu& edt_menu, bool is_root = false);
        void build_panels(UiDockSpace& dock_space);

    private:
        Ref<UiMainWindow> m_ui_window;
        Ref<UiDockSpace>  m_dock_space;

        EdtMenuBarManager* m_menu_bar_manager = nullptr;
        EdtPanelManager*   m_panel_manager    = nullptr;
        EdtIconManager*    m_icon_manager     = nullptr;
        Window*            m_platform_window  = nullptr;

        int   m_menu_title_padding     = 40;
        float m_menu_icons_scale       = 1.0f;
        bool  m_need_menu_bar_update   = true;
        bool  m_need_panels_update     = true;
        bool  m_need_toggle_fullscreen = false;
    };

}// namespace wmoge