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

#include "asset/asset.hpp"
#include "rtti/traits.hpp"

namespace wmoge {

    /** 
     * @class EcsSection
     * @brief Base class for ecs config section, which is a part of ecs config file.
     */
    class EcsSection : public RttiObject {
    public:
        WG_RTTI_CLASS(EcsSection, RttiObject)
    };

    WG_RTTI_CLASS_BEGIN(EcsSection) {
        WG_RTTI_FACTORY();
    }
    WG_RTTI_END;

    /** 
     * @class EcsSectionSystem
     * @brief Configures some system execution by its name.
     */
    class EcsSectionSystem : public RttiObject {
    public:
        WG_RTTI_CLASS(EcsSectionSystem, RttiObject)

        std::string name;
    };

    WG_RTTI_CLASS_BEGIN(EcsSectionSystem) {
        WG_RTTI_FACTORY();
        WG_RTTI_FIELD(name, {});
    }
    WG_RTTI_END;

    /** 
     * @class EcsSectionGroup
     * @brief Configures a group of ecs sections, which can be other sub-groups or systems.
     */
    class EcsSectionGroup : public RttiObject {
    public:
        WG_RTTI_CLASS(EcsSectionGroup, RttiObject)

        std::vector<Ref<EcsSection>> children;
    };

    WG_RTTI_CLASS_BEGIN(EcsSectionGroup) {
        WG_RTTI_FACTORY();
        WG_RTTI_FIELD(children, {RttiOptional});
    }
    WG_RTTI_END;

    /** 
     * @struct EcsConfigDesc
     * @brief Description of the ecs configuration.
     */
    struct EcsConfigDesc {
        WG_RTTI_STRUCT(EcsConfigDesc)

        std::vector<Ref<EcsSection>> sections;
    };

    WG_RTTI_STRUCT_BEGIN(EcsConfigDesc) {
        WG_RTTI_FIELD(sections, {RttiOptional});
    }
    WG_RTTI_END;

    /**
     * @class EcsConfig
     * @brief Asset which contains configuration of ecs systems execution, which can be used to configure game loop.
     */
    class EcsConfig : public Asset {
    public:
        WG_RTTI_CLASS(EcsConfig, Asset)

        EcsConfig() = default;

        void                               set_desc(EcsConfigDesc desc) { m_desc = std::move(desc); }
        [[nodiscard]] const EcsConfigDesc& get_desc() const { return m_desc; }

    private:
        EcsConfigDesc m_desc;
    };

    WG_RTTI_CLASS_BEGIN(EcsConfig) {
        WG_RTTI_FACTORY();
        WG_RTTI_FIELD(m_desc, {RttiOptional});
    }
    WG_RTTI_END;

}// namespace wmoge