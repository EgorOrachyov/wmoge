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

#include "core/async.hpp"
#include "core/callback_queue.hpp"
#include "core/flat_map.hpp"
#include "core/synchronization.hpp"
#include "core/task_manager.hpp"
#include "ecs/ecs_archetype.hpp"
#include "ecs/ecs_entity.hpp"
#include "ecs/ecs_limits.hpp"
#include "ecs/ecs_memory.hpp"
#include "ecs/ecs_query.hpp"
#include "ecs/ecs_registry.hpp"
#include "ecs/ecs_type.hpp"

#include <cassert>
#include <deque>
#include <functional>
#include <mutex>

namespace wmoge {

    /**
     * @class EcsWorld
     * @brief Container which manages created entities and components
     *
     * Typical usage of a world:
     *
     *  1. Allocate an entity using allocate method, save entity id
     *  2. Call make to construct an entity
     *  3. Process entity in updates, systems, queries
     *  4. Call destroy on entity
     *
     *  If you run in jobs or in systems update, for steps 2) and 4) use queue
     *  to schedule commands, which will be executed on `sync` step.
     */
    class EcsWorld {
    public:
        EcsWorld(class EcsRegistry* ecs_registry);
        ~EcsWorld();

        /** @brief Allocates new entity for later creation */
        [[nodiscard]] EcsEntity allocate_entity();

        /** @brief Create new entity within world with requested archetype */
        void make_entity(const EcsEntity& entity, const EcsArchetype& arch);

        /** @brief Swap entity components data to other entity */
        void swap_entity(const EcsEntity& dst, const EcsEntity& src);

        /** @brief Change existing entity arch to a new archetype */
        void rearch_entity(const EcsEntity& entity, const EcsArchetype& new_arch);

        /** @brief Destroys entity by a handle */
        void destroy_entity(const EcsEntity& entity);

        /** @brief Checks whenever entity with given handle is still alive in the world */
        [[nodiscard]] bool is_alive(const EcsEntity& entity) const;

        /** @brief Return archetype of given entity by its handle */
        [[nodiscard]] EcsArchetype get_arch(const EcsEntity& entity) const;

        /** @brief Returns component existing or new (possibly changes enity arch) */
        template<class Component>
        [[nodiscard]] Component& get_or_create_component(const EcsEntity& entity);

        /** @brief Returns component for read-only operations */
        template<class Component>
        [[nodiscard]] const Component& get_component(const EcsEntity& entity) const;

        /** @brief Returns component for read-write operations */
        template<class Component>
        [[nodiscard]] Component& get_component_rw(const EcsEntity& entity) const;

        /** @brief Query if entity has given component */
        template<class Component>
        [[nodiscard]] bool has_component(const EcsEntity& entity) const;

        /** @brief Possibly add new arch to the world allocating space */
        void register_arch(EcsArchetype arch);

        /** @brief Exec function for each entity matching query */
        void execute(const EcsAccess& access, const EcsQueryFunction& func);

        /** @brief Exec function for each entity matching query in async job */
        Async execute_async(TaskManager* task_manager, Async depends_on, const EcsAccess& access, const EcsQueryFunction& func);

        /** @brief Exec function for each entity matching query in async parallel job */
        Async execute_parallel(TaskManager* task_manager, Async depends_on, const EcsAccess& access, const EcsQueryFunction& func);

        /** @brief Clear world destroying all entities */
        void clear();

    private:
        EcsChunkedArray<EcsEntityInfo, EcsLimits::MAX_NUM_CHUNKS> m_entity_info;
        std::deque<EcsEntity>                                     m_entity_pool;
        std::atomic_int                                           m_entity_count{0};
        SpinMutex                                                 m_entity_mutex;

        flat_map<EcsArchetype, int> m_archetype_to_idx;
        std::vector<EcsArchetype>   m_arch_by_idx;
        SpinMutex                   m_archetype_mutex;

        mutable SpinMutex m_mutex;
    };

    template<class Component>
    inline Component& EcsWorld::get_or_create_component(const EcsEntity& entity) {
        assert(entity.is_valid());
        assert(is_alive(entity));

        const EcsEntityInfo& entity_info = m_entity_info[entity.idx];
        const EcsArchetype&  enity_arch  = m_arch_by_idx[entity_info.arch];

        if (!enity_arch.has_component<Component>()) {
            EcsArchetype new_arch = enity_arch;
            new_arch.set_component<Component>();
            rearch_entity(entity, new_arch);
        }

        return get_component_rw<Component>(entity);
    }

    template<class Component>
    const Component& EcsWorld::get_component(const EcsEntity& entity) const {
        assert(entity.is_valid());
        assert(is_alive(entity));

        const EcsEntityInfo& entity_info = m_entity_info[entity.idx];
        return *(m_arch_storage[entity_info.arch]->template get_component<Component>(entity_info.storage));
    }

    template<class Component>
    Component& EcsWorld::get_component_rw(const EcsEntity& entity) const {
        assert(entity.is_valid());
        assert(is_alive(entity));

        const EcsEntityInfo& entity_info = m_entity_info[entity.idx];
        return *(m_arch_storage[entity_info.arch]->template get_component<Component>(entity_info.storage));
    }

    template<class Component>
    bool EcsWorld::has_component(const EcsEntity& entity) const {
        assert(entity.is_valid());
        assert(is_alive(entity));

        const EcsEntityInfo& entity_info = m_entity_info[entity.idx];
        return m_arch_by_idx[entity_info.arch].template has_component<Component>();
    }

}// namespace wmoge
