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

#include "core/flat_map.hpp"
#include "icon/edt_icon.hpp"
#include "render/icon/icon.hpp"

namespace wmoge {

    /**
     * @class EdtIconManager
     * @brief Manager for loading and storing editor icons sets
     */
    class EdtIconManager {
    public:
        EdtIconManager() = default;

        void                              add_atlas(Strid name, Ref<IconAtlas> atlas);
        void                              set_null(Icon icon);
        [[nodiscard]] std::optional<Icon> try_find_icon(const EdtIcon& icon);
        [[nodiscard]] Icon                find_icon(const EdtIcon& icon);
        [[nodiscard]] Ref<IconAtlas>      find_atlas(Strid name);

    private:
        flat_map<Strid, Ref<IconAtlas>> m_atlases;
        Icon                            m_null_icon;
    };

}// namespace wmoge