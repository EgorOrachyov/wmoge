// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/numeric.hpp>

#include <new>

namespace wmoge {

    namespace detail {

        // Starting a byte array implicitly creates the enclosing T array without constructing its elements.
        template<typename T>
        T* start_storage(void* storage, usize bytes) noexcept {
            return reinterpret_cast<T*>(::new (storage) byte[bytes]);
        }

    } // namespace detail

    template<typename T>
    [[nodiscard]] T* try_allocate_storage(Allocator& allocator, usize count, AllocationMeta meta) noexcept {
        WG_VERIFY(count != 0);
        usize bytes = 0;
        if (!try_multiply(count, sizeof(T), bytes)) {
            return nullptr;
        }

        void* ptr = allocator.try_allocate(bytes, alignof(T), meta);
        return ptr ? detail::start_storage<T>(ptr, bytes) : nullptr;
    }

    template<typename T>
    [[nodiscard]] T* allocate_storage(Allocator& allocator, usize count, AllocationMeta meta) noexcept {
        auto* ptr = try_allocate_storage<T>(allocator, count, meta);
        WG_VERIFY(ptr);
        return ptr;
    }

} // namespace wmoge
