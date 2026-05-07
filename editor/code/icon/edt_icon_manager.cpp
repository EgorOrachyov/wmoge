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

#include "edt_icon_manager.hpp"

namespace wmoge {

    void EdtIconManager::add_atlas(Strid name, Ref<IconAtlas> atlas) {
        if (!atlas) {
            return;
        }
        m_atlases[name] = atlas;
    }

    void EdtIconManager::set_null(Icon icon) {
        m_null_icon = icon;
    }

    std::optional<Icon> EdtIconManager::try_find_icon(const EdtIcon& icon) {
        if (icon.name.empty()) {
            return m_null_icon;
        }
        for (const auto& [_, atlas] : m_atlases) {
            auto query = atlas->try_find_icon(icon.name);
            if (query) {
                return query;
            }
        }
        return std::nullopt;
    }

    Icon EdtIconManager::find_icon(const EdtIcon& icon) {
        return try_find_icon(icon).value_or(m_null_icon);
    }

    Ref<IconAtlas> EdtIconManager::find_atlas(Strid name) {
        auto query = m_atlases.find(name);
        return query != m_atlases.end() ? query->second : nullptr;
    }

}// namespace wmoge