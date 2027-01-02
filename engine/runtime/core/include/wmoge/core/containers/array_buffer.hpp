// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array_range.hpp>
#include <wmoge/core/memory/memory_block.hpp>

namespace wmoge {

    /** @brief Owns live elements in exclusively borrowed, aligned storage. */
    template<typename T>
    class ArrayBuffer : public detail::ArrayRange<T> {
    public:
        explicit ArrayBuffer(MemoryBlock storage) noexcept {
            if (storage.empty()) {
                return;
            }

            WG_VERIFY(is_aligned(storage.data, alignof(T)));
            this->m_capacity = storage.size / sizeof(T);
            if (this->m_capacity) {
                this->m_data = detail::start_storage<T>(storage.data, this->m_capacity * sizeof(T));
            }
        }

        ~ArrayBuffer() { this->clear(); }
        ArrayBuffer(ArrayBuffer&& other) noexcept { this->take(other); }

        ArrayBuffer& operator=(ArrayBuffer&& other) noexcept {
            if (this != &other) {
                this->clear();
                this->take(other);
            }

            return *this;
        }
    };

} // namespace wmoge
