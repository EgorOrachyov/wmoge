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
#include "action/edt_action_attributes.hpp"
#include "action/edt_action_manager.hpp"
#include "rtti/traits.hpp"

namespace wmoge {

    class EdtActionBuiltIn : public RttiObject {
    public:
        WG_RTTI_CLASS(EdtActionBuiltIn, RttiObject)

        EdtActionBuiltIn() = default;

        EdtActionRef new_scene;
        EdtActionRef open_scene;
        EdtActionRef new_project;
        EdtActionRef open_project;
        EdtActionRef settings;
        EdtActionRef fullscreen;
        EdtActionRef ext;

        EdtActionRef undo;
        EdtActionRef redo;
        EdtActionRef history;
        EdtActionRef remove;
        EdtActionRef rename;
        EdtActionRef duplicate;
        EdtActionRef cut;
        EdtActionRef copy;
        EdtActionRef paste;

        EdtActionRef about;
        EdtActionRef license;
        EdtActionRef documentation;

        void setup(EdtActionManager* mng) {
            new_scene    = mng->make_new("New Scene...");
            open_scene   = mng->make_new("Open Scene...");
            new_project  = mng->make_new("New Project...");
            open_project = mng->make_new("Open Project...");
            settings     = mng->make_new("Settings");
            fullscreen   = mng->make_new("Fullscreen");
            ext          = mng->make_new("Exit");

            about         = mng->make_new("About");
            license       = mng->make_new("License");
            documentation = mng->make_new("Documentation");
        }
    };

    WG_RTTI_CLASS_BEGIN(EdtActionBuiltIn) {
        WG_RTTI_META_DATA({EdtRttiAction});
        WG_RTTI_FIELD(settings, {EdtRttiAction,
                                 EdtRttiActionIcon(""),
                                 EdtRttiActionHelp(""),
                                 EdtRttiActionMenu("main", "File", "EDITOR")});
        WG_RTTI_FIELD(fullscreen, {EdtRttiAction,
                                   EdtRttiActionIcon(""),
                                   EdtRttiActionHelp(""),
                                   EdtRttiActionMenu("main", "File", "EDITOR")});
        WG_RTTI_FIELD(ext, {EdtRttiAction,
                            EdtRttiActionIcon(""),
                            EdtRttiActionHelp(""),
                            EdtRttiActionMenu("main", "File", "OTHER")});
    }
    WG_RTTI_END;

}// namespace wmoge