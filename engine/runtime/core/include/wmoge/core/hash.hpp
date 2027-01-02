// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/uuid.hpp>

#include <functional>

namespace wmoge {

    /** @brief Ephemeral table hashing. Specialize for additional key types. */
    template<typename K>
    struct Hash : std::hash<K> {};

    /** @brief Uses the existing 64-bit identifier as the table hash. */
    template<>
    struct Hash<StringId> {
        usize operator()(StringId id) const noexcept { return id.hash(); }
    };

    /** @brief Includes both the slot index and generation in the table hash. */
    template<typename Tag>
    struct Hash<Handle<Tag>> {
        usize operator()(Handle<Tag> h) const noexcept { return h.hash(); }
    };

    /** @brief Hashes the live text bytes independently of inline capacity. */
    template<usize N>
    struct Hash<FixedString<N>> {
        usize operator()(const FixedString<N>& s) const noexcept { return Hash<StringView>{}(s.view()); }
    };

    /** @brief Hashes all 16 UUID bytes in canonical order. */
    template<>
    struct Hash<Uuid> {
        usize operator()(const Uuid& id) const noexcept {
            return Hash<StringView>{}({reinterpret_cast<const char*>(id.bytes), 16});
        }
    };

    /** @brief Hashes the underlying UUID within its typed identity domain. */
    template<typename T>
    struct Hash<PersistentId<T>> {
        usize operator()(PersistentId<T> id) const noexcept { return Hash<Uuid>{}(id.uuid()); }
    };

} // namespace wmoge
