// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/allocation_meta.hpp>
#include <wmoge/core/types.hpp>

#include <algorithm>

namespace wmoge::ecs::detail {

    /** @brief Make room for more elements. Doubles the capacity, so that steady frames stop allocating. */
    template<typename Container>
    void make_room(Container& container, usize count, AllocationMeta meta) noexcept {
        constexpr usize MIN_CAPACITY = 16;
        const usize     size         = container.size() + count;
        if (size > container.capacity()) {
            container.reserve((std::max)({size, container.capacity() * 2, MIN_CAPACITY}), meta);
        }
    }

    template<typename Container, typename T>
    void push(Container& container, const T& value, AllocationMeta meta) noexcept {
        make_room(container, 1, meta);
        container.push_back(value);
    }

} // namespace wmoge::ecs::detail
