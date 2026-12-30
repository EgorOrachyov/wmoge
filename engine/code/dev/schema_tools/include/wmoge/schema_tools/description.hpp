// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#if WG_ENABLE_NON_RETAIL
    #include <vector>
    #include <wmoge/core/span.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/core/uuid.hpp>

namespace wmoge::schema {
    template<typename T>
    using AssetRefSource = PersistentId<T>;
} // namespace wmoge::schema

namespace wmoge::schema_tools {
    struct ArrayOps {
        usize (*size)(const void*);
        void (*resize)(void*, usize);
        void* (*element)(void*, usize);
        bool (*get_bit)(const void*, usize){};
        void (*set_bit)(void*, usize, bool){};
    };

    template<typename T>
    inline constexpr ArrayOps array_ops{
        [](const void* array) { return static_cast<const std::vector<T>*>(array)->size(); },
        [](void* array, usize n) { static_cast<std::vector<T>*>(array)->resize(n); },
        [](void* array, usize i) -> void* { return &(*static_cast<std::vector<T>*>(array))[i]; }
    };
    // vector<bool> returns proxy references, so no element address exists.
    template<>
    inline constexpr ArrayOps array_ops<bool>{
        [](const void* array) { return static_cast<const std::vector<bool>*>(array)->size(); },
        [](void* array, usize n) { static_cast<std::vector<bool>*>(array)->resize(n); },
        nullptr,
        [](const void* array, usize i) { return (*static_cast<const std::vector<bool>*>(array))[i]; },
        [](void* array, usize i, bool value) { (*static_cast<std::vector<bool>*>(array))[i] = value; }
    };

    struct MemberDescription {
        StringView      name, type, initial, attributes, documentation;
        usize           offset;
        const ArrayOps* array;
        bool            contains_asset_refs;
        bool            editor_only;
        bool            on_demand;
    };

    struct Description {
        StringView                    name, kind, attributes, documentation;
        Span<const MemberDescription> members;
        bool                          contains_asset_refs;
    };
} // namespace wmoge::schema_tools
#endif
