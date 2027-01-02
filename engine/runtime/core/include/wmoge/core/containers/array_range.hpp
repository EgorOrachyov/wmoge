// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/span.hpp>

#include <memory>
#include <utility>

namespace wmoge::detail {

    /** @brief Operations on a contiguous live prefix. The owner provisions storage and clears before release. */
    template<typename T>
    class ArrayRange {
    public:
        using value_type      = T;
        using size_type       = usize;
        using difference_type = isize;
        using reference       = T&;
        using const_reference = const T&;
        using pointer         = T*;
        using const_pointer   = const T*;
        using iterator        = T*;
        using const_iterator  = const T*;

        [[nodiscard]] usize size() const noexcept { return m_size; }
        [[nodiscard]] usize capacity() const noexcept { return m_capacity; }
        [[nodiscard]] bool empty() const noexcept { return !m_size; }
        [[nodiscard]] bool full() const noexcept { return m_size == m_capacity; }
        T* data() noexcept { return m_data; }
        const T* data() const noexcept { return m_data; }
        T* begin() noexcept { return data(); }
        const T* begin() const noexcept { return data(); }
        T* end() noexcept { return m_data + m_size; }
        const T* end() const noexcept { return m_data + m_size; }
        const T* cbegin() const noexcept { return begin(); }
        const T* cend() const noexcept { return end(); }
        Span<T> as_span() noexcept { return {m_data, m_size}; }
        Span<const T> as_span() const noexcept { return {m_data, m_size}; }
        T* try_get(usize index) noexcept { return index < m_size ? m_data + index : nullptr; }
        const T* try_get(usize index) const noexcept { return index < m_size ? m_data + index : nullptr; }

        T& operator[](usize index) noexcept {
            WG_VERIFY(index < m_size);
            return m_data[index];
        }

        const T& operator[](usize index) const noexcept {
            WG_VERIFY(index < m_size);
            return m_data[index];
        }

        T& front() noexcept { return (*this)[0]; }
        const T& front() const noexcept { return (*this)[0]; }
        T& back() noexcept { return (*this)[m_size - 1]; }
        const T& back() const noexcept { return (*this)[m_size - 1]; }

        template<typename... Args>
        T* try_emplace_back(Args&&... args) {
            if (full()) {
                return nullptr;
            }

            T* value = std::construct_at(m_data + m_size, std::forward<Args>(args)...);
            ++m_size;
            return value;
        }

        template<typename... Args>
        T& emplace_back(Args&&... args) {
            T* value = try_emplace_back(std::forward<Args>(args)...);
            WG_VERIFY(value);
            return *value;
        }

        T& push_back(const T& value) { return emplace_back(value); }
        T& push_back(T&& value) { return emplace_back(std::move(value)); }
        T* try_push_back(const T& value) { return try_emplace_back(value); }
        T* try_push_back(T&& value) { return try_emplace_back(std::move(value)); }

        bool try_append(Span<const T> values) {
            if (values.size() > m_capacity - m_size) {
                return false;
            }

            for (const auto& value : values) {
                emplace_back(value);
            }

            return true;
        }

        void append(Span<const T> values) { WG_VERIFY(try_append(values)); }

        void pop_back() noexcept {
            WG_VERIFY(m_size);
            std::destroy_at(m_data + --m_size);
        }

        void clear() noexcept {
            while (m_size) {
                pop_back();
            }
        }

        void resize(usize n) {
            WG_VERIFY(n <= m_capacity);
            while (m_size > n) {
                pop_back();
            }

            while (m_size < n) {
                emplace_back();
            }
        }

        void remove_at(usize index) {
            WG_VERIFY(index < m_size);
            for (usize i = index + 1; i < m_size; ++i) {
                m_data[i - 1] = std::move(m_data[i]);
            }

            pop_back();
        }

        void remove_swap(usize index) {
            WG_VERIFY(index < m_size);
            if (index != m_size - 1) {
                m_data[index] = std::move(back());
            }

            pop_back();
        }

    protected:
        ArrayRange()                             = default;
        ~ArrayRange()                            = default;
        ArrayRange(const ArrayRange&)            = delete;
        ArrayRange& operator=(const ArrayRange&) = delete;

        void take(ArrayRange& other) noexcept {
            m_data     = std::exchange(other.m_data, nullptr);
            m_capacity = std::exchange(other.m_capacity, 0);
            m_size     = std::exchange(other.m_size, 0);
        }

        T*    m_data     = nullptr;
        usize m_size     = 0;
        usize m_capacity = 0;
    };

} // namespace wmoge::detail
