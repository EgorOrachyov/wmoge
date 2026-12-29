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
#include "ecs/ecs_access.hpp"
#include "ecs/ecs_entity_id.hpp"
#include "ecs/ecs_limits.hpp"
#include "ecs/ecs_type.hpp"

namespace wmoge {

    class EcsRegistry;

    class EcsArchetype {
    public:
        EcsArchetype(array_view<EcsTypeInfo> components_info, const EcsComponentMask& component_mask, int chunk_size);

        [[nodiscard]] int allocate_entity();
        void              remove_entity(int entity_idx, bool& was_swapped);

        [[nodiscard]] int                     get_size() const { return m_size; }
        [[nodiscard]] int                     get_capacity() const { return m_capacity; }
        [[nodiscard]] int                     get_chunk_size() const { return m_chunk_size; }
        [[nodiscard]] int                     get_entities_per_chunk() const { return m_entities_per_chunk; }
        [[nodiscard]] const EcsComponentMask& get_component_mask() const { return m_component_mask; }

        [[nodiscard]] void*        get_component_raw(int entity_idx, int component_idx) const;
        [[nodiscard]] EcsEntityId& get_entity_id(int entity_idx) const;

    private:
        struct Chunk {
            std::unique_ptr<std::uint8_t[]> buffer;
            EcsEntityId*                    entities   = nullptr;
            std::uint8_t*                   components = nullptr;
        };

        std::vector<Chunk>                         m_chunks;
        std::array<int, EcsLimits::MAX_COMPONENTS> m_component_offsets{};
        EcsComponentMask                           m_component_mask;
        array_view<EcsTypeInfo>                    m_components_info;
        int                                        m_size               = 0;
        int                                        m_capacity           = 0;
        int                                        m_chunk_size         = 0;
        int                                        m_entities_per_chunk = 0;
    };

    class EcsArchetypeStorage {
    public:
        EcsArchetypeStorage(int chunk_size, array_view<EcsTypeInfo> components_info);

        [[nodiscard]] int           get_or_create_archetype(const EcsComponentMask& mask);
        [[nodiscard]] EcsArchetype& get_archetype(int idx);

    private:
        flat_map<EcsComponentMask, int>            m_archetype_idx_map;
        std::vector<std::unique_ptr<EcsArchetype>> m_archetypes;
        array_view<EcsTypeInfo>                    m_components_info;
        int                                        m_chunk_size = 0;
    };

}// namespace wmoge