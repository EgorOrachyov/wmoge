// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array_range.hpp>
#include <wmoge/core/status.hpp>

namespace wmoge {

    /** @brief Owning array. Growth invalidates all borrows. Removal invalidates affected elements. */
    template<typename T>
    class Array : public detail::ArrayRange<T> {
    public:
        explicit Array(Allocator& allocator) noexcept
            : m_allocator(allocator) {}
        ~Array() { release(); }

        Array(Array&& other) noexcept
            : m_allocator(other.m_allocator) {
            this->take(other);
        }

        Array& operator=(Array&& other) noexcept {
            WG_VERIFY(&m_allocator == &other.m_allocator);
            if (this != &other) {
                release();
                this->take(other);
            }

            return *this;
        }

        Status try_reserve(usize n, AllocationMeta meta) {
            if (n <= this->m_capacity) {
                return StatusCode::Ok;
            }

            usize bytes = 0;
            if (!try_multiply(n, sizeof(T), bytes)) {
                return StatusCode::Overflow;
            }

            auto* ptr = m_allocator.try_allocate(bytes, alignof(T), meta);
            if (!ptr) {
                return StatusCode::OutOfMemory;
            }

            auto*       storage = detail::start_storage<T>(ptr, bytes);
            const usize live    = this->m_size;
            for (usize i = 0; i < live; ++i) {
                std::construct_at(storage + i, std::move_if_noexcept(this->m_data[i]));
            }

            release();
            this->m_data     = storage;
            this->m_size     = live;
            this->m_capacity = n;
            return StatusCode::Ok;
        }

        void reserve(usize n, AllocationMeta meta) { WG_VERIFY(try_reserve(n, meta)); }

        void release() noexcept {
            this->clear();
            m_allocator.deallocate(this->m_data);
            this->m_data     = nullptr;
            this->m_capacity = 0;
        }

        /** @brief Copy disjoint live elements into existing capacity. */
        void copy_from(Span<const T> source) {
            WG_VERIFY(source.size() <= this->capacity());
            if (!source.empty()) {
                const auto start = reinterpret_cast<uptr>(source.data());
                const auto own   = reinterpret_cast<uptr>(this->data());
                WG_VERIFY(start + source.size_bytes() <= own || own + this->capacity() * sizeof(T) <= start);
            }

            this->clear();
            this->append(source);
        }

    private:
        Allocator& m_allocator;
    };

} // namespace wmoge
