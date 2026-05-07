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

#include "core/status.hpp"

namespace wmoge {
    class IocContainer;
    class PluginManager;
    class Engine;
    class EdtCfg;
    class EdtActionManager;
    class EdtMenuBarManager;
    class EdtPanelManager;
    class EdtMainWindow;
    class EdtActions;
    class EdtIconManager;
}// namespace wmoge

namespace wmoge {

    /**
     * @class EdtEditor
     * @brief Global editor state giving access for other systems
     *
     * Editor provides a single point for accessing for essential editor
     * runtime systems, allows to custom signal handles, query managers,
     * add plugins and customize editor behaviour.
     */
    class EdtEditor {
    public:
        EdtEditor(IocContainer* ioc_container);

        Status init();
        Status shutdown();
        Status update();

        void request_close();
        bool close_requested() const;

        [[nodiscard]] Engine*            engine();
        [[nodiscard]] EdtActionManager*  action_manager();
        [[nodiscard]] EdtIconManager*    icon_manager();
        [[nodiscard]] EdtMenuBarManager* menu_bar_manager();
        [[nodiscard]] EdtPanelManager*   panel_manager();
        [[nodiscard]] EdtMainWindow*     main_window();
        [[nodiscard]] EdtActions*        actions();
        [[nodiscard]] EdtCfg*            config();

    private:
        Engine*            m_engine           = nullptr;
        EdtActionManager*  m_action_manager   = nullptr;
        EdtIconManager*    m_icon_manager     = nullptr;
        EdtMenuBarManager* m_menu_bar_manager = nullptr;
        EdtPanelManager*   m_panel_manager    = nullptr;
        EdtMainWindow*     m_main_window      = nullptr;
        EdtActions*        m_actions          = nullptr;
        EdtCfg*            m_config           = nullptr;
        PluginManager*     m_plugin_manager   = nullptr;
        IocContainer*      m_ioc_container    = nullptr;
    };

}// namespace wmoge