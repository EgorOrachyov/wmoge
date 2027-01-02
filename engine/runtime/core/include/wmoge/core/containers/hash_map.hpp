// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/hash_table.hpp>

namespace wmoge {

    namespace detail {

        template<typename K, typename V, typename H, typename E>
        using MapStorage = HashTable<K, ankerl::unordered_dense::map<K, V, H, E, TableValues<std::pair<K, V>>>>;

    } // namespace detail

    /** @brief Explicit-capacity map. Structural changes invalidate iterators and value borrows. */
    template<typename K, typename V, typename Hasher = Hash<K>, typename Equal = std::equal_to<K>>
    class HashMap final : public detail::MapStorage<K, V, Hasher, Equal> {
        using Base = detail::MapStorage<K, V, Hasher, Equal>;

    public:
        /** @brief Existing or inserted value. Exhaustion returns a null pointer. */
        struct Insertion {
            V*   value;
            bool inserted;
        };

        using Base::Base;

        const V* find(const K& key) const {
            auto it = this->m_table.find(key);
            return it == this->m_table.end() ? nullptr : std::addressof(it->second);
        }

        V* find(const K& key) { return const_cast<V*>(std::as_const(*this).find(key)); }

        const V& get(const K& key) const {
            auto* ptr = find(key);
            WG_VERIFY(ptr);
            return *ptr;
        }

        V& get(const K& key) {
            auto* ptr = find(key);
            WG_VERIFY(ptr);
            return *ptr;
        }

        template<typename Key, typename... Args>
        Insertion try_emplace(Key&& key, Args&&... args) {
            if (this->full()) {
                return {find(key), false};
            }

            auto result = this->m_table.try_emplace(std::forward<Key>(key), std::forward<Args>(args)...);
            return {std::addressof(result.first->second), result.second};
        }

        template<typename Key, typename... Args>
        Insertion emplace(Key&& key, Args&&... args) {
            auto r = try_emplace(std::forward<Key>(key), std::forward<Args>(args)...);
            WG_VERIFY(r.value);
            return r;
        }

        template<typename Key, typename Value>
        Insertion try_insert(Key&& key, Value&& value) {
            return try_emplace(std::forward<Key>(key), std::forward<Value>(value));
        }

        template<typename Key, typename Value>
        Insertion insert(Key&& key, Value&& value) {
            return emplace(std::forward<Key>(key), std::forward<Value>(value));
        }

        template<typename Key, typename Value>
        Insertion try_insert_or_assign(Key&& key, Value&& value) {
            if (auto* ptr = find(key)) {
                *ptr = std::forward<Value>(value);
                return {ptr, false};
            }

            return try_insert(std::forward<Key>(key), std::forward<Value>(value));
        }

        template<typename Key, typename Value>
        Insertion insert_or_assign(Key&& key, Value&& value) {
            auto r = try_insert_or_assign(std::forward<Key>(key), std::forward<Value>(value));
            WG_VERIFY(r.value);
            return r;
        }
    };

} // namespace wmoge
