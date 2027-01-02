// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/save/save_buffer.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/core/memory/memory_utils.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::save {

    Status SaveBuffer::reserve(usize capacity) noexcept {
        if (capacity <= m_capacity) {
            return StatusCode::Ok;
        }

        byte* const data = try_allocate_storage<byte>(m_allocator, capacity, WG_ALLOC_META("save buffer"));
        if (!data) {
            return StatusCode::OutOfMemory;
        }

        if (m_size) {
            std::memcpy(data, m_data, m_size);
        }

        m_allocator.deallocate(m_data);
        m_data     = data;
        m_capacity = capacity;
        return StatusCode::Ok;
    }

    byte* SaveBuffer::grow(usize size) noexcept {
        constexpr usize MIN_CAPACITY = 64 * 1'024;
        if (size > m_capacity - m_size) {
            if (size > static_cast<usize>(-1) / 4 - m_size
                || !reserve(std::max({m_size + size, m_capacity * 2, MIN_CAPACITY}))) {
                return nullptr;
            }
        }

        byte* const bytes = m_data + m_size;
        m_size += size;
        return bytes;
    }

    void SaveBuffer::truncate(usize size) noexcept {
        WG_VERIFY(size <= m_size);
        m_size = size;
    }

    void SaveBuffer::release() noexcept {
        m_allocator.deallocate(m_data);
        m_data = nullptr;
        m_size = m_capacity = 0;
    }

} // namespace wmoge::save
