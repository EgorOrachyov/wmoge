// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/component.hpp>

#include <atomic>

namespace wmoge::ecs {

    // Access words. The parameters of a system use them to declare everything that affects scheduling.

    /** @brief Component of the processed entity. */
    template<Component T>
    struct Read {};

    /** @brief Mutable component of the processed entity. */
    template<Component T>
    struct Write {};

    /** @brief Read or Write of a component that may be missing. Passed as a pointer. */
    template<typename Access>
    struct Optional;

    template<Component T>
    struct Optional<Read<T>> {};

    template<Component T>
    struct Optional<Write<T>> {};

    /** @brief Entities that have the component. */
    template<Component T>
    struct With {};

    /** @brief Entities that lack the component. */
    template<Component T>
    struct Without {};

    /** @brief Entities whose component was written since the system last ran. */
    template<Component T>
    struct Changed {};

    /** @brief Component of any entity. */
    template<Component T>
    struct ReadAny {};

    /** @brief Mutable component of any entity. Needs Parallel::Single. */
    template<Component T>
    struct WriteAny {};

    template<WorldData T>
    struct ReadWorld {};

    /** @brief Mutable world data. Needs Parallel::Single. */
    template<WorldData T>
    struct WriteWorld {};

    template<Message M>
    struct Send {};

    /** @brief Messages to the matching entities. Without component words, also those to the world. */
    template<Message M>
    struct Receive {};

    /** @brief Last values of removed components registered with track_removal. Needs Parallel::Single. */
    template<Component T>
    struct Removed {};

    /** @brief Mutable component that counts as changed only after edit(). Null if an optional component is missing. */
    template<Component T>
    class Mut {
    public:
        Mut() noexcept = default;

        Mut(T* value, u32* entity_version, std::atomic<u32>* chunk_version, u32 version) noexcept
            : m_value(value),
              m_entity_version(entity_version),
              m_chunk_version(chunk_version),
              m_version(version) {}

        explicit operator bool() const noexcept { return m_value != nullptr; }
        const T& operator*() const noexcept { return get(); }
        const T* operator->() const noexcept { return &get(); }

        [[nodiscard]] const T& get() const noexcept {
            WG_ASSERT(m_value);
            return *m_value;
        }

        /** @brief Mark the component as changed and return it. */
        [[nodiscard]] T& edit() const noexcept {
            WG_ASSERT(m_value);
            if (m_entity_version) {
                *m_entity_version = m_version;
            }

            m_chunk_version->store(m_version, std::memory_order_relaxed);
            return *m_value;
        }

    private:
        T*                m_value          = nullptr;
        u32*              m_entity_version = nullptr; ///< Null unless single entities are tracked.
        std::atomic<u32>* m_chunk_version  = nullptr;
        u32               m_version        = 0;
    };

    namespace detail {

        enum class AccessKind : u8 {
            Read,
            Write,
            OptionalRead,
            OptionalWrite,
            With,
            Without,
            Changed,
            ReadAny,
            WriteAny,
            ReadWorld,
            WriteWorld,
            Send,
            Receive,
            Removed,
        };

        /** @brief One declared access of a system. */
        struct Access {
            AccessKind kind;
            TypeKey    type;
        };

        /** @brief Selects entities or their components. */
        [[nodiscard]] constexpr bool is_component_word(AccessKind kind) noexcept {
            return kind <= AccessKind::Changed;
        }

        /** @brief Passed to the function of `each`. */
        [[nodiscard]] constexpr bool is_argument(AccessKind kind) noexcept {
            return kind <= AccessKind::OptionalWrite || kind == AccessKind::Receive;
        }

        [[nodiscard]] constexpr bool is_mutable_argument(AccessKind kind) noexcept {
            return kind == AccessKind::Write || kind == AccessKind::OptionalWrite;
        }

        template<typename Word>
        struct WordTraits;

        template<AccessKind KIND, Named T>
        struct WordTraitsBase {
            using Type = T;
            static constexpr Access ACCESS{KIND, TYPE_KEY<T>};
        };

        template<typename T>
        struct WordTraits<Read<T>> : WordTraitsBase<AccessKind::Read, T> {
            static_assert(!std::is_empty_v<T>, "A tag has no value to read. Use With");
        };

        template<typename T>
        struct WordTraits<Write<T>> : WordTraitsBase<AccessKind::Write, T> {
            static_assert(!std::is_empty_v<T>, "A tag has no value to write");
        };

        template<typename T>
        struct WordTraits<Optional<Read<T>>> : WordTraitsBase<AccessKind::OptionalRead, T> {};
        template<typename T>
        struct WordTraits<Optional<Write<T>>> : WordTraitsBase<AccessKind::OptionalWrite, T> {
            static_assert(!std::is_empty_v<T>, "A tag has no value to write");
        };
        template<typename T>
        struct WordTraits<With<T>> : WordTraitsBase<AccessKind::With, T> {};
        template<typename T>
        struct WordTraits<Without<T>> : WordTraitsBase<AccessKind::Without, T> {};
        template<typename T>
        struct WordTraits<Changed<T>> : WordTraitsBase<AccessKind::Changed, T> {};
        template<typename T>
        struct WordTraits<ReadAny<T>> : WordTraitsBase<AccessKind::ReadAny, T> {};
        template<typename T>
        struct WordTraits<WriteAny<T>> : WordTraitsBase<AccessKind::WriteAny, T> {};
        template<typename T>
        struct WordTraits<ReadWorld<T>> : WordTraitsBase<AccessKind::ReadWorld, T> {};
        template<typename T>
        struct WordTraits<WriteWorld<T>> : WordTraitsBase<AccessKind::WriteWorld, T> {};
        template<typename T>
        struct WordTraits<Send<T>> : WordTraitsBase<AccessKind::Send, T> {};
        template<typename T>
        struct WordTraits<Receive<T>> : WordTraitsBase<AccessKind::Receive, T> {};
        template<typename T>
        struct WordTraits<Removed<T>> : WordTraitsBase<AccessKind::Removed, T> {};

    } // namespace detail

} // namespace wmoge::ecs
