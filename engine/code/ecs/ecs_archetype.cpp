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

#include "ecs_archetype.hpp"

namespace wmoge {

    EcsArchetypeStorage::EcsArchetypeStorage(int num_elements_per_chunk, std::array<RttiRefStruct, EcsLimits::MAX_COMPONENTS> component_types)
        : m_components(num_elements_per_chunk, std::move(component_types)),
          m_entities(num_elements_per_chunk) {
    }

    int EcsArchetypeStorage::add_entity_mt(EcsEntity entity) {
        const const int idx = m_entities.push_back_mt(std::move(entity));
        m_components.ensure_size_mt(idx + 1);
        m_components.construct_at(idx);
        return idx;
    }

    int EcsArchetypeStorage::add_entity(EcsEntity entity) {
        const int idx = m_entities.push_back(std::move(entity));
        m_components.ensure_size(idx + 1);
        m_components.construct_at(idx);
        return idx;
    }

    void* EcsArchetypeStorage::get_component_raw(int entity_idx, int component_idx) const {
        return m_components.get_element_raw(entity_idx, component_idx);
    }

    void EcsArchetypeStorage::remove_entity(int entity_idx, bool& was_swapped) {
        m_components.remove(entity_idx, was_swapped);
        m_entities.remove(entity_idx, was_swapped);
    }

    void EcsArchetypeStorage::clear() {
        m_entities.clear();
        m_components.clear();
    }

}//namespace wmoge