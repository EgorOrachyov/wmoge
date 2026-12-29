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

#include "ecs/ecs_limits.hpp"

#include <numeric>

namespace wmoge {

    /**
     * @class EcsEntityId
     * @brief Unique id of an entity in ecs storage
     */
    struct EcsEntityId {
        const std::uint32_t idx = 0;
        const std::uint32_t gen = 0;

        constexpr EcsEntityId() = default;
        constexpr EcsEntityId(std::uint32_t idx, std::uint32_t gen) : idx(idx), gen(gen) {}

        bool operator==(const EcsEntityId& other) const { return idx == other.idx && gen == other.gen; }
        bool operator!=(const EcsEntityId& other) const { return !(*this == other); }
    };

    static_assert(sizeof(EcsEntityId) == 8, "EcsEntityId must be 8 bytes");

    static constexpr EcsEntityId ECS_ENTITY_ID_INVALID = {std::numeric_limits<std::uint32_t>::max(), std::numeric_limits<std::uint32_t>::max()};

}// namespace wmoge