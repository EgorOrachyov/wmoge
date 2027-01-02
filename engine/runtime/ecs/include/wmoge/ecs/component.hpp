// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <concepts>
#include <type_traits>

namespace wmoge::ecs {

    inline constexpr usize MAX_COMPONENT_SIZE = 4096;
    inline constexpr usize MAX_MESSAGE_SIZE   = 1024;
    inline constexpr usize MAX_ALIGNMENT      = 64;

    /** @brief Type with a static constexpr NAME, its identity. Generated components use their full schema name. */
    template<typename T>
    concept Named = std::same_as<T, std::remove_cvref_t<T>> && requires {
        { T::NAME } -> std::convertible_to<StringView>;
    };

    /** @brief Plain data of an entity. A tag has no fields and uses no memory. */
    template<typename T>
    concept Component = Named<T> && std::is_trivially_copyable_v<T> && std::is_nothrow_default_constructible_v<T>
                        && sizeof(T) <= MAX_COMPONENT_SIZE && alignof(T) <= MAX_ALIGNMENT;

    /** @brief Plain data sent to an entity or to the world. */
    template<typename T>
    concept Message =
        Named<T> && std::is_trivially_copyable_v<T> && sizeof(T) <= MAX_MESSAGE_SIZE && alignof(T) <= MAX_ALIGNMENT;

    /** @brief Object that exists once per world. A constructor may take the allocator of the registry. */
    template<typename T>
    concept WorldData =
        Named<T> && std::is_nothrow_destructible_v<T>
        && (std::is_nothrow_constructible_v<T, Allocator&> || std::is_nothrow_default_constructible_v<T>);

    /** @brief Identity of a type, with its name for diagnostics. */
    struct TypeKey {
        StringId   id;
        StringView name; ///< Static text.
    };

    template<Named T>
    inline constexpr TypeKey TYPE_KEY{StringId::from_string(T::NAME), T::NAME};

    /** @brief Refer to a component in a list of companions. */
    template<Component T>
    [[nodiscard]] constexpr TypeKey component() noexcept {
        return TYPE_KEY<T>;
    }

} // namespace wmoge::ecs
