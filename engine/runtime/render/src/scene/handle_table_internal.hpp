// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/render/render_types.hpp>

#include <mutex>
#include <tuple>

namespace wmoge::render::detail {

    /** @brief Return the slot of a handle. It selects entries in the tables of the scene and the GPU. */
    template<typename T>
    [[nodiscard]] constexpr u32 get_index(Handle<T> handle) noexcept {
        return static_cast<u32>(handle.hash());
    }

    /**
     * @brief Handles of one kind of scene object, kept apart from the data that rendering reads.
     * Simulation reserves them. Rendering releases them after the removal was applied.
     */
    template<typename T>
    class HandleTable {
    public:
        explicit HandleTable(Allocator& allocator) noexcept
            : m_slots(allocator) {}

        Status initialize(u32 capacity) noexcept {
            return m_slots.try_reserve(capacity, WG_ALLOC_META("render handles"));
        }

        /** @brief Return null if no slot is free. */
        [[nodiscard]] Handle<T> reserve() noexcept {
            const std::lock_guard lock(m_mutex);
            return m_slots.try_emplace();
        }

        void release(Handle<T> handle) noexcept {
            const std::lock_guard lock(m_mutex);
            m_slots.destroy(handle);
        }

        [[nodiscard]] bool is_valid(Handle<T> handle) const noexcept {
            const std::lock_guard lock(m_mutex);
            return m_slots.is_valid(handle);
        }

    private:
        struct Slot {};

        mutable std::mutex   m_mutex;
        BoundedPool<Slot, T> m_slots;
    };

    /** @brief Handles of all objects of one scene. */
    struct SceneHandles {
        explicit SceneHandles(Allocator& allocator) noexcept
            : instances(allocator),
              lights(allocator),
              decals(allocator),
              fake_lights(allocator),
              flares(allocator),
              probe_volumes(allocator),
              reflection_probes(allocator),
              fog_volumes(allocator) {}

        /** @brief Return the table of one kind of object. */
        template<typename T>
        [[nodiscard]] HandleTable<T>& get() noexcept {
            return std::get<HandleTable<T>&>(
                std::tie(instances, lights, decals, fake_lights, flares, probe_volumes, reflection_probes, fog_volumes)
            );
        }

        HandleTable<Instance>        instances;
        HandleTable<Light>           lights;
        HandleTable<DecalInstance>   decals;
        HandleTable<FakeLight>       fake_lights;
        HandleTable<Flare>           flares;
        HandleTable<ProbeVolume>     probe_volumes;
        HandleTable<ReflectionProbe> reflection_probes;
        HandleTable<FogVolume>       fog_volumes;
    };

} // namespace wmoge::render::detail
