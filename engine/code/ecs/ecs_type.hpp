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

#include "core/string_id.hpp"
#include "rtti/struct.hpp"
#include "rtti/type_ref.hpp"

#include <functional>
#include <string>

namespace wmoge {

    /**
     * @class EcsIndexedTypeBase
     * @brief Base class for any engine ecs indexed type
     */
    template<typename TypeOwner>
    struct EcsIndexedTypeBase {
        static int   IDX;
        static Strid NAME;

        static bool is(int id) { return id == IDX; }
        static bool is(const std::string& name) { return name == NAME.str(); }
        static bool is(const Strid& name) { return name == NAME; }

        static void bind(int id, const Strid& name) {
            IDX  = id;
            NAME = name;
        }
    };

    template<typename TypeOwner>
    int EcsIndexedTypeBase<TypeOwner>::IDX = -1;

    template<typename TypeOwner>
    Strid EcsIndexedTypeBase<TypeOwner>::NAME;

    /**
     * @struct EcsComponent
     * @brief Represents a component type in the ECS
     */
    template<typename TypeOwner>
    struct EcsComponent : public EcsIndexedTypeBase<TypeOwner> {
    };

    /**
     * @struct EcsMessage
     * @brief Represents a message type in the ECS
     */
    template<typename TypeOwner>
    struct EcsMessage : public EcsIndexedTypeBase<TypeOwner> {
    };

    /**
     * @struct EcsFeature
     * @brief Represents a feature type in the ECS
     */
    template<typename TypeOwner>
    struct EcsFeature : public EcsIndexedTypeBase<TypeOwner> {
    };

    /**
     * @struct EcsEnvMember
     * @brief Represents an environment member type in the ECS
     */
    template<typename TypeOwner>
    struct EcsEnvMember : public EcsIndexedTypeBase<TypeOwner> {
    };

    /**
     * @class EcsTypeInfo
     * @brief Holds information required to work with ecs type, such as component or message
     */
    struct EcsTypeInfo {
        Strid         name;
        int           idx  = -1;
        int           size = -1;
        RttiRefStruct rtti_type;
    };

}// namespace wmoge
