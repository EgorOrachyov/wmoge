// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/hash.hpp>
#include <wmoge/core/result.hpp>

#include <ankerl/unordered_dense.h>

namespace wmoge::detail {

    /** @brief Shares one allocation source and the current reservation metadata across both buffers. */
    struct TableStorage {
        Allocator*     owner;
        AllocationMeta meta{};
    };

    /** @brief Adapts explicit WMOGE allocation to the backendâ€™s rebound index allocator. */
    template<typename T>
    struct TableAllocator {
        using value_type = T;
        TableStorage* storage;

        explicit TableAllocator(TableStorage& binding) noexcept
            : storage(&binding) {}

        template<typename U>
        TableAllocator(const TableAllocator<U>& other) noexcept
            : storage(other.storage) {}
        bool operator==(const TableAllocator& other) const noexcept { return storage->owner == other.storage->owner; }
        T* try_allocate(usize count) noexcept { return try_allocate_storage<T>(*storage->owner, count, storage->meta); }

        // Keep the guard out of line so MSVC does not diagnose the backend's subsequent code as unreachable.
        WG_NO_INLINE T* allocate(usize count) {
            WG_VERIFY(count == 0, "Unexpected implicit index growth");
            return nullptr;
        }

        void deallocate(T* ptr, usize) noexcept { storage->owner->deallocate(ptr); }
    };

    /** @brief Stores dense entries in a WMOGE array with recoverable growth. */
    template<typename T>
    class TableValues : public Array<T> {
    public:
        using allocator_type = TableAllocator<T>;

        explicit TableValues(allocator_type alloc) noexcept
            : Array<T>(*alloc.storage->owner),
              m_alloc(alloc) {}

        TableValues(TableValues&& other, allocator_type alloc) noexcept
            : Array<T>(std::move(other)),
              m_alloc(alloc) {}

        TableValues(TableValues&&) = default;

        allocator_type get_allocator() const noexcept { return m_alloc; }
        bool try_reserve(usize n) { return Array<T>::try_reserve(n, m_alloc.storage->meta).is_ok(); }
        void reserve(usize n) { WG_VERIFY(n <= this->capacity()); }

    private:
        allocator_type m_alloc;
    };

    /** @brief Enforces the logical entry limit independently of backend bucket capacity. */
    template<typename K, typename Backend>
    class HashTable {
        using Alloc = typename Backend::allocator_type;

    public:
        explicit HashTable(Allocator& allocator) noexcept
            : m_storage{&allocator},
              m_table(Alloc(m_storage)) {}

        HashTable(HashTable&& other) noexcept
            : m_storage{other.m_storage.owner},
              m_table(std::move(other.m_table), Alloc(m_storage)),
              m_limit(std::exchange(other.m_limit, 0)) {}

        HashTable& operator=(HashTable&& other) noexcept {
            WG_VERIFY(m_storage.owner == other.m_storage.owner);
            if (this != &other) {
                std::destroy_at(&m_table);
                std::construct_at(&m_table, std::move(other.m_table), Alloc(m_storage));
                m_limit = std::exchange(other.m_limit, 0);
            }

            return *this;
        }

        [[nodiscard]] usize size() const noexcept { return m_table.size(); }
        [[nodiscard]] usize capacity() const noexcept { return m_limit; }
        [[nodiscard]] bool empty() const noexcept { return !size(); }
        [[nodiscard]] bool full() const noexcept { return size() == m_limit; }
        [[nodiscard]] bool contains(const K& key) const { return m_table.contains(key); }
        bool remove(const K& key) { return m_table.erase(key) != 0; }
        auto begin() const noexcept { return m_table.begin(); }
        auto end() const noexcept { return m_table.end(); }
        void clear() noexcept { m_table.clear(); }

        void release() noexcept {
            std::destroy_at(&m_table);
            std::construct_at(&m_table, Alloc(m_storage));
            m_limit = 0;
        }

        Status try_reserve(usize n, AllocationMeta meta) {
            if (n <= m_limit) {
                return StatusCode::Ok;
            }

            if (n > m_table.max_size()) {
                return StatusCode::OutOfCapacity;
            }

            m_storage.meta     = meta;
            const bool success = m_table.try_reserve(n);
            m_storage.meta     = {};
            if (!success) {
                return StatusCode::OutOfMemory;
            }

            m_limit = n;
            return StatusCode::Ok;
        }

        void reserve(usize n, AllocationMeta meta) { WG_VERIFY(try_reserve(n, meta)); }

    protected:
        ~HashTable() = default;

    private:
        TableStorage m_storage;

    protected:
        Backend m_table;

    private:
        usize m_limit = 0;
    };

} // namespace wmoge::detail
