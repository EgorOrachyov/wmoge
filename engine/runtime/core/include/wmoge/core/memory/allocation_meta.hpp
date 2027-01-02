// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_MEMORY_TRACKING
    #include <wmoge/core/string_view.hpp>

    #include <source_location>
#endif

namespace wmoge {

    /** @brief Original allocation site. Label storage must remain valid through diagnostic reporting. */
    struct AllocationMeta {
#if WG_ENABLE_MEMORY_TRACKING
        StringView           label;    ///< Static-lifetime label.
        std::source_location location; ///< Original caller, preserved by forwarding allocators.
#endif
    };

} // namespace wmoge

/** @brief Capture the allocation site only when detailed tracking is enabled. */
#if WG_ENABLE_MEMORY_TRACKING
    #define WG_ALLOC_META(label)                                                                                       \
        ::wmoge::AllocationMeta {                                                                                      \
            (label), std::source_location::current()                                                                   \
        }
#else
    #define WG_ALLOC_META(label)                                                                                       \
        ::wmoge::AllocationMeta {}
#endif
