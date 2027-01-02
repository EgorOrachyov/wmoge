// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    class Allocator;
    class PageAllocator;
    class SystemAllocator;

    template<>
    struct di::ServiceTraits<Allocator> {
        static constexpr StringView NAME = "core.allocator";
    };

    template<>
    struct di::ServiceTraits<PageAllocator> {
        static constexpr StringView NAME = "core.page_allocator";
    };

    template<>
    struct di::ServiceTraits<SystemAllocator> {
        static constexpr StringView NAME = "core.system_allocator";
    };

} // namespace wmoge
