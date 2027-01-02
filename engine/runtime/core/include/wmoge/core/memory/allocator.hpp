// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/memory/allocation_meta.hpp>
#include <wmoge/core/types.hpp>

#include <cstddef>

namespace wmoge {

    /** @brief Stable owner of individually released storage. Return all allocations before destruction. */
    class Allocator {
    public:
        static constexpr usize DEFAULT_ALIGNMENT = alignof(std::max_align_t);

        Allocator() noexcept = default;
        virtual ~Allocator() = default;

        Allocator(const Allocator&)            = delete;
        Allocator(Allocator&&)                 = delete;
        Allocator& operator=(const Allocator&) = delete;
        Allocator& operator=(Allocator&&)      = delete;

        [[nodiscard]] void* allocate(usize size, AllocationMeta meta) noexcept {
            return allocate(size, DEFAULT_ALIGNMENT, meta);
        }

        /** @brief Acquire uninitialized bytes. Failure is fatal. */
        [[nodiscard]] void* allocate(usize size, usize alignment, AllocationMeta meta) noexcept {
            void* ptr = try_allocate(size, alignment, meta);
            WG_VERIFY(ptr != nullptr, "Required allocation failed");
            return ptr;
        }

        [[nodiscard]] void* try_allocate(usize size, AllocationMeta meta) noexcept {
            return try_allocate(size, DEFAULT_ALIGNMENT, meta);
        }

        /** @brief Return null on exhaustion. Size must be positive and alignment a power of two. */
        [[nodiscard]] void* try_allocate(usize size, usize alignment, AllocationMeta meta) noexcept {
            WG_VERIFY(size != 0 && is_valid_alignment(alignment));
            return try_allocate_impl(size, alignment, meta);
        }

        /** @brief Release storage from this instance after ending all object lifetimes and borrows. */
        void deallocate(void* ptr) noexcept {
            if (ptr != nullptr) {
                deallocate_impl(ptr);
            }
        }

    private:
        virtual void* try_allocate_impl(usize size, usize alignment, AllocationMeta meta) noexcept = 0;
        virtual void deallocate_impl(void* ptr) noexcept                                           = 0;
    };

} // namespace wmoge
