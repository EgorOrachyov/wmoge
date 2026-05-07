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

#include "edt_panel_about.hpp"

#include "asset/asset_manager.hpp"

#include "action/edt_actions.hpp"
#include "panel/edt_panel_manager.hpp"

namespace wmoge {

    void EdtPanelTypeAbout::init(EdtPanelManager* owner) {
        m_owner = owner;
    }

    void EdtPanelTypeAbout::load_markup(AssetManager* asset_mamanger) {
        m_markup = asset_mamanger->load_wait("editor/views/about_window.uixml").cast<UiMarkup>();
    }

    void EdtPanelTypeAbout::bind_common_actions(EdtActions* actions) {
        //actions->help.about->on_execute().bind([this](auto args) {
        //    m_owner->open_panel(get_name());
        //});
    }

    Strid EdtPanelTypeAbout::get_name() {
        return SID("edt.panel.help.about");
    }

    Ref<EdtPanel> EdtPanelTypeAbout::create_panel() {
        return make_ref<EdtPanelAbout>(this);
    }

    EdtPanelAbout::EdtPanelAbout(EdtPanelTypeAbout* type) : m_type(type) {
    }

    Strid EdtPanelAbout::get_unique_key() {
        return m_type->get_name();
    }

    Ref<UiElement> EdtPanelAbout::build_ui() {
        if (!m_type->get_markup()) {
            return nullptr;
        }
        return m_type->get_markup()->make_elements();
    }

}// namespace wmoge