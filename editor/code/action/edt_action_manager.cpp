#include "edt_action_manager.hpp"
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

#include "edt_action_manager.hpp"

namespace wmoge {

    Ref<EdtAction> EdtActionManager::make_new(EdtActionDesc desc) {
        Ref<EdtAction> action              = make_ref<EdtAction>(std::move(desc));
        m_actions[action->get_desc().name] = action;
        return action;
    }

    Ref<EdtAction> EdtActionManager::make_new(std::string_view name) {
        EdtActionDesc desc;
        desc.name = SID(name);
        return make_new(std::move(desc));
    }

    Ref<EdtAction> EdtActionManager::make_new(std::string_view name, RttiSubclass<EdtActionContext> context_type, EdtActionExecute on_execute, EdtActionExecute can_execute) {
        EdtActionDesc desc;
        desc.name             = SID(name);
        desc.context_type     = context_type;
        Ref<EdtAction> action = make_new(std::move(desc));
        action->bind_can_execute(std::move(can_execute));
        action->bind_on_execute(std::move(on_execute));
        return action;
    }

    Ref<EdtAction> EdtActionManager::find(Strid name) {
        auto query = m_actions.find(name);
        return query != m_actions.end() ? query->second : nullptr;
    }

    void EdtActionManager::remove(Strid name) {
        auto query = m_actions.find(name);
        if (query != m_actions.end()) {
            m_actions.erase(query);
        }
    }

    void EdtActionManager::list(std::vector<Ref<EdtAction>>& actions) {
        for (const auto& entry : m_actions) {
            actions.push_back(entry.second);
        }
    }

}// namespace wmoge
