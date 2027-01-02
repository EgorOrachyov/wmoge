// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/hash.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::ecs {

    namespace detail {

        /** @brief Slot index and generation in one world. */
        template<typename Tag>
        class WorldHandle {
        public:
            constexpr WorldHandle() noexcept = default;

            constexpr WorldHandle(u32 index, u32 generation) noexcept
                : m_index(index),
                  m_generation(generation) {}

            constexpr bool operator==(const WorldHandle&) const noexcept = default;

            [[nodiscard]] static constexpr WorldHandle from_hash(u64 hash) noexcept {
                return {static_cast<u32>(hash), static_cast<u32>(hash >> 32)};
            }

            [[nodiscard]] constexpr u64 hash() const noexcept {
                return (static_cast<u64>(m_generation) << 32) | m_index;
            }

            [[nodiscard]] constexpr u32 get_index() const noexcept { return m_index; }
            [[nodiscard]] constexpr u32 get_generation() const noexcept { return m_generation; }

        private:
            u32 m_index      = 0;
            u32 m_generation = 0;
        };

    } // namespace detail

    /** @brief Weak reference to an entity, valid only in its world. The default is null. */
    class Entity final : public detail::WorldHandle<Entity> {
    public:
        using WorldHandle::WorldHandle;
        constexpr Entity() noexcept = default;

        constexpr explicit Entity(WorldHandle handle) noexcept
            : WorldHandle(handle) {}

        constexpr explicit operator bool() const noexcept { return !is_null(); }
        [[nodiscard]] constexpr bool is_null() const noexcept { return get_generation() == 0; }

        /** @brief Restore an entity from its 64 bits, such as a resolved reference of a schema. */
        [[nodiscard]] static constexpr Entity from_hash(u64 hash) noexcept {
            return Entity(WorldHandle::from_hash(hash));
        }
    };

    /** @brief Entities that are loaded and unloaded together. The default is a group that always exists. */
    class EntityGroup final : public detail::WorldHandle<EntityGroup> {
    public:
        using WorldHandle::WorldHandle;
        constexpr EntityGroup() noexcept = default;

        [[nodiscard]] constexpr bool is_default() const noexcept { return get_index() == 0; }
    };

    static_assert(sizeof(Entity) == 8 && std::is_trivially_copyable_v<Entity>);

} // namespace wmoge::ecs

namespace wmoge {

    template<>
    struct Hash<ecs::Entity> {
        usize operator()(ecs::Entity entity) const noexcept { return entity.hash(); }
    };

} // namespace wmoge
