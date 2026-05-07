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

#include "io/cfg_val.hpp"

namespace wmoge {

    class CfgValManager;

    /**
     * @class EdtCfg
     * @brief Editor common configuration variables stored in one place
     */
    class EdtCfg {
    public:
        struct Common {
            CfgValString root_manifest{"editor.common.root_manifest", "editor/assets.manifest"};
            CfgValString default_icons{"editor.common.default_icons", "editor/icons/icons.icon_atlas"};
            CfgValString default_style{"editor.common.default_style", "editor/styles/dark.style"};

            void bind(CfgValManager* cfg_manager);
        };

        struct Ui {
            CfgValFloat menu_icons_scale{"editor.ui.menu_icons_scale", 0.5f};
            CfgValInt   menu_lable_padding{"editor.ui.menu_lable_padding", 30};

            void bind(CfgValManager* cfg_manager);
        };

        Common common;
        Ui     ui;

        void bind(CfgValManager* cfg_manager);
    };

}// namespace wmoge