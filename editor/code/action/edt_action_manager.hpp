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
#include "core/flat_map.hpp"

namespace wmoge {

    /**
     * @class EdtActionManager
     * @brief Manager to store and manage all actions in the editor
     */
    class EdtActionManager {
    public:
        EdtActionManager() = default;

        [[nodiscard]] Ref<EdtAction> make_new(EdtActionDesc desc);
        [[nodiscard]] Ref<EdtAction> make_new(std::string_view name);
        [[nodiscard]] Ref<EdtAction> make_new(std::string_view name, RttiSubclass<EdtActionContext> context_type, EdtActionExecute on_execute, EdtActionExecute can_execute = {});
        [[nodiscard]] Ref<EdtAction> find(Strid name);
        void                         remove(Strid name);
        void                         list(std::vector<Ref<EdtAction>>& actions);

    private:
        flat_map<Strid, Ref<EdtAction>> m_actions;
    };

}// namespace wmoge