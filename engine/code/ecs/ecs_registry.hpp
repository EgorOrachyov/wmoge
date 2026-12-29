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
#include "core/string_id.hpp"
#include "ecs/ecs_limits.hpp"
#include "ecs/ecs_system.hpp"
#include "ecs/ecs_type.hpp"
#include "rtti/type.hpp"

#include <array>
#include <memory>
#include <mutex>

namespace wmoge {

    /**
     * @class EcsRegistry
     * @brief Manages global ecs state and static info
     */
    class EcsRegistry {
    public:
        EcsRegistry() = default;

        [[nodiscard]] const EcsTypeInfo&   get_component_info(int idx);
        [[nodiscard]] const EcsTypeInfo&   get_message_info(int idx);
        [[nodiscard]] const EcsTypeInfo&   get_feature_info(int idx);
        [[nodiscard]] const EcsTypeInfo&   get_env_member_info(int idx);
        [[nodiscard]] const EcsSystemInfo& get_system_info(int idx);

        [[nodiscard]] int get_chunk_size() const { return m_chunk_size; }
        [[nodiscard]] int get_num_component_types() const { return m_component_types; }
        [[nodiscard]] int get_num_message_types() const { return m_message_types; }
        [[nodiscard]] int get_num_feature_types() const { return m_features_types; }
        [[nodiscard]] int get_num_env_member_types() const { return m_env_types; }
        [[nodiscard]] int get_num_systems() const { return (int) m_systems_info.size(); }

        [[nodiscard]] array_cview<EcsTypeInfo>   get_components_info() const { return {m_components_info.data(), m_component_types}; }
        [[nodiscard]] array_cview<EcsTypeInfo>   get_messages_info() const { return {m_messages_info.data(), m_message_types}; }
        [[nodiscard]] array_cview<EcsTypeInfo>   get_features_info() const { return {m_features_info.data(), m_features_types}; }
        [[nodiscard]] array_cview<EcsTypeInfo>   get_env_members_info() const { return {m_env_info.data(), m_env_types}; }
        [[nodiscard]] array_cview<EcsSystemInfo> get_systems_info() const { return m_systems_info; }

        template<typename Component>
        void register_component(const std::string_view& name);

        template<typename Message>
        void register_message(const std::string_view& name);

        template<typename Feature>
        void register_feature(const std::string_view& name);

        template<typename EnvMember>
        void register_env_member(const std::string_view& name);

        template<EcsSystemType SystemType, typename SystemFunc>
        void register_system(SystemFunc system_func, const std::string_view& name);

    private:
        template<typename IndexedType, int IndexLimit>
        void register_type(const std::string_view& name, std::array<EcsTypeInfo, IndexLimit>& infos, int& type_index);

        std::array<EcsTypeInfo, EcsLimits::MAX_COMPONENTS>  m_components_info;// type info of component, indexed by component id
        std::array<EcsTypeInfo, EcsLimits::MAX_MESSAGES>    m_messages_info;  // type info of message, indexed by message id
        std::array<EcsTypeInfo, EcsLimits::MAX_FEATURES>    m_features_info;  // type info of feature, indexed by feature id
        std::array<EcsTypeInfo, EcsLimits::MAX_ENV_MEMBERS> m_env_info;       // type info of env member, indexed by env member id
        std::vector<EcsSystemInfo>                          m_systems_info;   // info of all registered systems, indexed by system id

        int m_chunk_size      = 16;// num elements in a single chunk for allocation
        int m_component_types = 0; // total num of registered component types
        int m_message_types   = 0; // total num of registered message types
        int m_features_types  = 0; // total num of registered feature types
        int m_env_types       = 0; // total num of registered env types
    };

    template<typename Component>
    void EcsRegistry::register_component(const std::string_view& name) {
        register_type<Component, EcsLimits::MAX_COMPONENTS>(name, m_components_info, m_component_types);
    }

    template<typename Message>
    inline void EcsRegistry::register_message(const std::string_view& name) {
        register_type<Message, EcsLimits::MAX_MESSAGES>(name, m_messages_info, m_message_types);
    }

    template<typename Feature>
    inline void EcsRegistry::register_feature(const std::string_view& name) {
        register_type<Feature, EcsLimits::MAX_FEATURES>(name, m_features_info, m_features_types);
    }

    template<typename EnvMember>
    inline void EcsRegistry::register_env_member(const std::string_view& name) {
        register_type<EnvMember, EcsLimits::MAX_ENV_MEMBERS>(name, m_env_info, m_env_types);
    }

    template<EcsSystemType SystemType, typename SystemFunc>
    inline void EcsRegistry::register_system(SystemFunc system_func, const std::string_view& name) {
        EcsSystemInfo info;
        info.name     = SIDDBG(name);
        info.type     = SystemType;
        info.idx      = (int) m_systems_info.size();
        info.executor = std::move(system_func);

        m_systems_info.push_back(std::move(info));
    }

    template<typename IndexedType, int IndexLimit>
    inline void EcsRegistry::register_type(const std::string_view& name, std::array<EcsTypeInfo, IndexLimit>& infos, int& type_index) {
        const int id = type_index++;
        assert(id < IndexLimit);

        EcsTypeInfo& info = infos[id];
        assert(info.idx == -1);

        IndexedType::bind(id, SIDDBG(name));
        info.name      = IndexedType::NAME;
        info.idx       = IndexedType::IDX;
        info.size      = sizeof(IndexedType);
        info.rtti_type = rtti_type<IndexedType>();
    }

}// namespace wmoge