// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/hash_table.hpp>

namespace wmoge {

    namespace detail {

        template<typename K, typename H, typename E>
        using SetStorage = HashTable<K, ankerl::unordered_dense::set<K, H, E, TableValues<K>>>;

    } // namespace detail

    /** @brief Explicit-capacity set. Structural changes invalidate key borrows. */
    template<typename K, typename Hasher = Hash<K>, typename Equal = std::equal_to<K>>
    class HashSet final : public detail::SetStorage<K, Hasher, Equal> {
        using Base = detail::SetStorage<K, Hasher, Equal>;

    public:
        using Base::Base;

        const K* find(const K& key) const {
            auto it = this->m_table.find(key);
            return it == this->m_table.end() ? nullptr : std::addressof(*it);
        }

        template<typename Key>
        Result<bool> try_insert(Key&& key) {
            if (this->contains(key)) {
                return false;
            }

            if (this->full()) {
                return StatusCode::OutOfCapacity;
            }

            return this->m_table.emplace(std::forward<Key>(key)).second;
        }

        template<typename Key>
        bool insert(Key&& key) {
            return try_insert(std::forward<Key>(key)).value();
        }
    };

} // namespace wmoge
