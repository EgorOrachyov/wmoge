// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL
    #include <wmoge/core/span.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/core/types.hpp>
    #include <wmoge/core/uuid.hpp>

    #include <vector>

namespace wmoge::schema {

    /** @brief Editable form of AssetRef, which holds the UUID of the asset. */
    template<typename T>
    using AssetRefSource = PersistentId<T>;

} // namespace wmoge::schema

namespace wmoge::schema_tools {

    /** @brief Type-erased operations of an editable growable array. */
    struct ArrayOps {
        usize (*size)(const void* array);                                ///< Return the element count.
        void (*resize)(void* array, usize count);                        ///< Add default elements or remove some.
        void* (*element)(void* array, usize index);                      ///< Borrow an element. Null for bool.
        bool (*get_bit)(const void* array, usize index)       = nullptr; ///< Read an element. Only for bool.
        void (*set_bit)(void* array, usize index, bool value) = nullptr; ///< Write an element. Only for bool.
    };

    /** @brief Operations of std::vector<T>. */
    template<typename T>
    inline constexpr ArrayOps array_ops{
        [](const void* array) { return static_cast<const std::vector<T>*>(array)->size(); },
        [](void* array, usize count) { static_cast<std::vector<T>*>(array)->resize(count); },
        [](void* array, usize index) -> void* { return &(*static_cast<std::vector<T>*>(array))[index]; }
    };

    /** @brief Operations of std::vector<bool>, whose packed elements have no address. */
    template<>
    inline constexpr ArrayOps array_ops<bool>{
        [](const void* array) { return static_cast<const std::vector<bool>*>(array)->size(); },
        [](void* array, usize count) { static_cast<std::vector<bool>*>(array)->resize(count); },
        nullptr,
        [](const void* array, usize index) { return (*static_cast<const std::vector<bool>*>(array))[index]; },
        [](void* array, usize index, bool value) { (*static_cast<std::vector<bool>*>(array))[index] = value; }
    };

    /** @brief Description of a field, or of a named enum or flags value. */
    struct MemberDescription {
        StringView      name;
        StringView      type;                ///< Schema type with full names.
        StringView      initial;             ///< Default as written in the schema. Empty if none.
        StringView      attributes;          ///< Comma-separated attributes in alphabetical order.
        StringView      documentation;       ///< Lines of the documentation comment.
        usize           offset;              ///< Bytes from the start of the editable struct.
        const ArrayOps* array;               ///< Null unless the field is a growable array.
        bool            contains_asset_refs; ///< Holds asset references directly or in nested values.
        bool            editor_only;         ///< Absent from cooked data.
        bool            on_demand;           ///< The referenced asset is not loaded automatically.
    };

    /** @brief Description of a schema type for tools and the editor. */
    struct Description {
        StringView                    name;                ///< Full schema name.
        StringView                    kind;                ///< Schema keyword, such as `asset`.
        StringView                    attributes;          ///< Comma-separated attributes in alphabetical order.
        StringView                    documentation;       ///< Lines of the documentation comment.
        Span<const MemberDescription> members;             ///< Members in schema order.
        bool                          contains_asset_refs; ///< Holds asset references directly or in nested values.
    };

} // namespace wmoge::schema_tools

#endif // WG_ENABLE_NON_RETAIL
