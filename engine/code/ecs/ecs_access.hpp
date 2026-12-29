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

#include <bitset>

namespace wmoge {

    using EcsComponentMask = std::bitset<EcsLimits::MAX_COMPONENTS>;

    enum class EcsOperationType {
        None,
        Read,
        ReadWrite,
    };

    enum class EcsFilterType {
        None,
        Required,
        Optional,
        Excluded,
    };

    struct EcsOperationMask {
        EcsComponentMask none;
        EcsComponentMask read;
        EcsComponentMask read_write;
    };

    struct EcsFilterMask {
        EcsComponentMask required;
        EcsComponentMask optional;
        EcsComponentMask excluded;
    };

    struct EcsAccessInfo {
        EcsOperationMask operation_mask;
        EcsFilterMask    filter_mask;
    };

    template<typename T, EcsOperationType op, EcsFilterType filter>
    struct EcsAccessComponent final {
        using ComponentType                              = T;
        static constexpr EcsOperationType OPERATION_TYPE = op;
        static constexpr EcsFilterType    FILTER_TYPE    = filter;
    };

    template<typename... Tags>
    class EcsAccessList final {
    public:
        static constexpr std::size_t TagsCount = sizeof...(Tags);
        using TagsTyple                        = std::tuple<Tags...>;

        constexpr EcsAccessList() noexcept = default;

        template<typename T>
        using Read = EcsAccessList<EcsAccessComponent<T, EcsOperationType::Read, EcsFilterType::Required>, Tags...>;

        template<typename T>
        using ReadOptional = EcsAccessList<EcsAccessComponent<T, EcsOperationType::Read, EcsFilterType::Optional>, Tags...>;

        template<typename T>
        using ReadWrite = EcsAccessList<EcsAccessComponent<T, EcsOperationType::ReadWrite, EcsFilterType::Required>, Tags...>;

        template<typename T>
        using ReadWriteOptional = EcsAccessList<EcsAccessComponent<T, EcsOperationType::ReadWrite, EcsFilterType::Optional>, Tags...>;

        template<typename T>
        using Require = EcsAccessList<EcsAccessComponent<T, EcsOperationType::None, EcsFilterType::Required>, Tags...>;

        template<typename T>
        using Exclude = EcsAccessList<EcsAccessComponent<T, EcsOperationType::None, EcsFilterType::Excluded>, Tags...>;

        static EcsAccessInfo get_access_info() {
            EcsAccessInfo info;

            for (std::size_t i = 0; i < TagsCount; i++) {
                using Tag = std::tuple_element_t<i, TagsTyple>;

                if constexpr (Tag::OPERATION_TYPE == EcsOperationType::None) {
                    info.operation_mask.none.set(Tag::ComponentType::ID);
                } else if constexpr (Tag::OPERATION_TYPE == EcsOperationType::Read) {
                    info.operation_mask.read.set(Tag::ComponentType::ID);
                } else if constexpr (Tag::OPERATION_TYPE == EcsOperationType::ReadWrite) {
                    info.operation_mask.read_write.set(Tag::ComponentType::ID);
                }

                if constexpr (Tag::FILTER_TYPE == EcsFilterType::Required) {
                    info.filter_mask.required.set(Tag::ComponentType::ID);
                } else if constexpr (Tag::FILTER_TYPE == EcsFilterType::Optional) {
                    info.filter_mask.optional.set(Tag::ComponentType::ID);
                } else if constexpr (Tag::FILTER_TYPE == EcsFilterType::Excluded) {
                    info.filter_mask.excluded.set(Tag::ComponentType::ID);
                }
            }

            return info;
        }
    };

    using EcsAccess = EcsAccessList<>;

}// namespace wmoge