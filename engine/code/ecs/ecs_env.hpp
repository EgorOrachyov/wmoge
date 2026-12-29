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

#include "core/array_view.hpp"
#include "ecs/ecs_limits.hpp"
#include "ecs/ecs_type.hpp"

namespace wmoge {

    /**
     * @class EcsEnv
     * @brief Environment for storing global ecs members, like singletons, that can be accessed by systems
     */
    class EcsEnv {
    public:
        EcsEnv(array_view<EcsTypeInfo> env_info);
        ~EcsEnv();

        template<typename EnvMember>
        EnvMember& get_member();

        template<typename EnvMember>
        const EnvMember& get_member() const;

        void*       get_member_raw(int idx);
        const void* get_member_raw(int idx) const;

    private:
        std::vector<std::uint8_t>                   m_buffer;
        std::array<int, EcsLimits::MAX_ENV_MEMBERS> m_offsets{};
        array_view<EcsTypeInfo>                     m_members_info;
    };

    template<typename EnvMember>
    inline EnvMember& EcsEnv::get_member() {
        return *reinterpret_cast<EnvMember*>(get_member_raw(EnvMember::IDX));
    }

    template<typename EnvMember>
    inline const EnvMember& EcsEnv::get_member() const {
        return *reinterpret_cast<const EnvMember*>(get_member_raw(EnvMember::IDX));
    }

}// namespace wmoge