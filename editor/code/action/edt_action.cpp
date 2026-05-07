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

#include "edt_action.hpp"

namespace wmoge {

    Ref<EdtAction> EdtAction::make_child(RttiSubclass<EdtActionContext> context_type) {
        EdtActionDesc new_desc    = m_desc;
        new_desc.context_type     = context_type;
        Ref<EdtAction> new_action = make_ref<EdtAction>(std::move(new_desc));
        m_children.push_back(new_action);
        return new_action;
    }

    Ref<EdtAction> EdtAction::find_for(RttiSubclass<EdtActionContext> context_type) {
        if (m_desc.context_type == context_type) {
            return Ref<EdtAction>(this);
        }
        for (const Ref<EdtAction>& child : m_children) {
            Ref<EdtAction> action = child->find_for(context_type);
            if (action) {
                return action;
            }
        }
        return nullptr;
    }

    void EdtAction::set_desc(EdtActionDesc desc) {
        m_desc = std::move(desc);
    }

    void EdtAction::bind_can_execute(EdtActionExecute func) {
        m_can_execute = std::move(func);
    }

    void EdtAction::bind_on_execute(EdtActionExecute func) {
        m_on_execute = std::move(func);
    }

    bool EdtAction::can_execute(const Ref<EdtActionContext>& context) {
        Ref<EdtAction> target = find_for(context->get_class());
        if (!target) {
            return false;
        }
        if (!target->m_can_execute) {
            return true;
        }
        return target->m_can_execute(context) == EdtActionState::Ready;
    }

    EdtActionState EdtAction::execute(const Ref<EdtActionContext>& context) {
        Ref<EdtAction> target = find_for(context->get_class());
        if (!target) {
            return EdtActionState::Disabled;
        }
        if (!target->m_on_execute) {
            return EdtActionState::Disabled;
        }
        return target->m_on_execute(context);
    }

}// namespace wmoge