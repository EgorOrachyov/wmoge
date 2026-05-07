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

#include "edt_cfg.hpp"

#include "io/cfg_val_manager.hpp"

namespace wmoge {

    void EdtCfg::Common::bind(CfgValManager* cfg_manager) {
        WG_CFG_BIND_VAL(cfg_manager, root_manifest, "Root assets manifest to load meta info into db");
        WG_CFG_BIND_VAL(cfg_manager, default_icons, "Default icon atlas asset with common editor icons");
        WG_CFG_BIND_VAL(cfg_manager, default_style, "Default style asset for editor ui");
    }

    void EdtCfg::Ui::bind(CfgValManager* cfg_manager) {
        WG_CFG_BIND_VAL(cfg_manager, menu_icons_scale, "Addition scale for icons in editor menu ui");
        WG_CFG_BIND_VAL(cfg_manager, menu_lable_padding, "Fake lable padding to make menu item wider");
    }

    void EdtCfg::bind(CfgValManager* cfg_manager) {
        common.bind(cfg_manager);
        ui.bind(cfg_manager);
    }

}// namespace wmoge