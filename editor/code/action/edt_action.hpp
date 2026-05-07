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

#include "action/edt_action_context.hpp"
#include "core/array_view.hpp"
#include "core/ref.hpp"
#include "icon/edt_icon.hpp"
#include "rtti/traits.hpp"
#include "rtti/type_ref.hpp"

#include <functional>
#include <vector>

namespace wmoge {

    class EdtAction;

    /** @brief Type of the action */
    enum class EdtActionViewType {
        Trigger,
        Toggle
    };

    /** @brief State of the action */
    enum class EdtActionState {
        Disabled,
        Ready,
        InProgress,
        Selected
    };

    /** @brief Function type for the action */
    using EdtActionExecute = std::function<EdtActionState(const Ref<EdtActionContext>&)>;

    /**
     * @class EdtActionDesc
     * @brief Describes common action info
     */
    struct EdtActionDesc {
        WG_RTTI_STRUCT(EdtActionDesc)

        Strid                          name;
        std::string                    title;
        std::string                    help;
        EdtIcon                        icon;
        EdtIcon                        icon_disabled;
        EdtActionViewType              type = EdtActionViewType::Trigger;
        RttiSubclass<EdtActionContext> context_type;
    };

    WG_RTTI_STRUCT_BEGIN(EdtActionDesc) {
        WG_RTTI_FIELD(name, {});
        WG_RTTI_FIELD(title, {});
        WG_RTTI_FIELD(help, {RttiOptional});
        WG_RTTI_FIELD(icon, {RttiOptional});
        WG_RTTI_FIELD(icon_disabled, {RttiOptional});
        WG_RTTI_FIELD(type, {RttiOptional});
        WG_RTTI_FIELD(context_type, {});
    }
    WG_RTTI_END;

    /**
     * @class EdtAction
     * @brief Represents an abstract action which can be triggered from anywhere in the editor
     */
    class EdtAction final : public RttiObject {
    public:
        WG_RTTI_CLASS(EdtAction, RttiObject)

        EdtAction() = default;
        EdtAction(EdtActionDesc desc) : m_desc(std::move(desc)) {}

        [[nodiscard]] Ref<EdtAction>       make_child(RttiSubclass<EdtActionContext> context_type);
        [[nodiscard]] Ref<EdtAction>       find_for(RttiSubclass<EdtActionContext> context_type);
        void                               bind_can_execute(EdtActionExecute func);
        void                               bind_on_execute(EdtActionExecute func);
        bool                               can_execute(const Ref<EdtActionContext>& context);
        EdtActionState                     execute(const Ref<EdtActionContext>& context);
        void                               set_title(std::string title) { m_desc.title = std::move(title); }
        void                               set_help(std::string help) { m_desc.help = std::move(help); }
        void                               set_icon(EdtIcon icon) { m_desc.icon = std::move(icon); }
        void                               set_desc(EdtActionDesc desc);
        [[nodiscard]] const EdtActionDesc& get_desc() const { return m_desc; }

    protected:
        EdtActionDesc               m_desc;
        EdtActionExecute            m_can_execute;
        EdtActionExecute            m_on_execute;
        std::vector<Ref<EdtAction>> m_children;
    };

    using EdtActionRef = Ref<EdtAction>;

    WG_RTTI_CLASS_BEGIN(EdtAction) {
        WG_RTTI_FACTORY();
        WG_RTTI_FIELD(m_desc, {});
    }
    WG_RTTI_END;

}// namespace wmoge