// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/world/region.hpp>

#include <algorithm>

namespace wmoge::world::detail {

    /** @brief Append to an array that grows and keeps its capacity. */
    template<typename T>
    void append(Array<T>& array, const T& value, AllocationMeta meta) noexcept {
        if (array.size() == array.capacity()) {
            array.reserve((std::max)(usize{16}, array.capacity() * 2), meta);
        }

        array.push_back(value);
    }

    /** @brief World data with the requests of systems until the next update of the world. */
    struct RegionRequests {
        static constexpr StringView NAME = "wmoge.world.RegionRequests";

        explicit RegionRequests(Allocator& allocator) noexcept
            : requests(allocator) {}

        Array<RegionRequest> requests;
    };

} // namespace wmoge::world::detail
