// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL
    #include <wmoge/core/span.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/core/types.hpp>
    #include <wmoge/core/uuid.hpp>

    #include <optional>
    #include <vector>

namespace wmoge::schema {

    struct Type;

    template<typename T>
    struct Optional;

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
        [](const void* array, usize index) -> bool { return (*static_cast<const std::vector<bool>*>(array))[index]; },
        [](void* array, usize index, bool value) { (*static_cast<std::vector<bool>*>(array))[index] = value; }
    };

    /** @brief Type-erased operations of an editable optional value. */
    struct OptionalOps {
        void* (*value)(void* optional);   ///< Borrow the value, or return null if it is absent.
        void* (*emplace)(void* optional); ///< Set and borrow a default value.
        void (*reset)(void* optional);    ///< Remove the value.
    };

    /** @brief Operations of the editable forms of `optional<T>`. */
    template<typename T>
    inline constexpr OptionalOps optional_ops{};

    template<typename T>
    inline constexpr OptionalOps optional_ops<std::optional<T>>{
        [](void* optional) -> void* {
            auto& value = *static_cast<std::optional<T>*>(optional);
            return value ? &*value : nullptr;
        },
        [](void* optional) -> void* { return &static_cast<std::optional<T>*>(optional)->emplace(); },
        [](void* optional) { static_cast<std::optional<T>*>(optional)->reset(); }
    };

    template<typename T>
    inline constexpr OptionalOps optional_ops<schema::Optional<T>>{
        [](void* optional) -> void* {
            auto& value = *static_cast<schema::Optional<T>*>(optional);
            return value.present ? &value.value : nullptr;
        },
        [](void* optional) -> void* {
            auto& value = *static_cast<schema::Optional<T>*>(optional);
            value       = {T{}, 1};
            return &value.value;
        },
        [](void* optional) { *static_cast<schema::Optional<T>*>(optional) = {}; }
    };

    /** @brief Type-erased operations of an editable struct. */
    struct ObjectOps {
        void* (*create)();             ///< Allocate an object with its defaults.
        void (*destroy)(void* object); ///< Free an object returned by `create`.
        void (*reset)(void* object);   ///< Restore all defaults.
    };

    template<typename T>
    inline constexpr ObjectOps object_ops{
        []() -> void* { return new T{}; },
        [](void* object) { delete static_cast<T*>(object); },
        [](void* object) { *static_cast<T*>(object) = T{}; }
    };

    /** @brief How generic code accesses an editable value. */
    enum class ValueKind : u8 {
        Bool,
        Signed,      ///< Signed integer of `size` bytes.
        Unsigned,    ///< Unsigned integer of `size` bytes.
        Float,       ///< `f32` or `f64`.
        Math,        ///< Math type of `count` numbers, described by `element`.
        String,      ///< std::string.
        StringId,    ///< std::string, of which cooking keeps the hash.
        FixedString, ///< FixedString of `count` bytes.
        Enum,        ///< Enum described by `target`.
        Flags,       ///< Combination of the bits described by `target`.
        Struct,      ///< Nested struct described by `target`.
        Asset,       ///< AssetRefSource.
        Entity,      ///< Uuid of an entity, or its node ID.
        Object,      ///< ObjectId of a persistent object.
        Uuid,        ///< Any other permanent ID.
        Array,       ///< std::vector, accessed through `array`.
        FixedArray,  ///< std::array of `count` elements.
        Optional,    ///< Optional value, accessed through `optional`.
    };

    struct Description;

    /** @brief Type of an editable value. Containers lead to their element. */
    struct ValueDescription {
        ValueKind               kind;
        StringView              name;                      ///< Schema type with full names.
        usize                   size;                      ///< Bytes of the editable value.
        u32                     count           = 0;       ///< Fixed length or capacity, otherwise zero.
        const ValueDescription* element         = nullptr; ///< Element of a container or number of a math type.
        const ArrayOps*         array           = nullptr;
        const OptionalOps*      optional        = nullptr;
        StringView              asset_type      = {};      ///< Full name of the referenced asset type.
        const Description& (*target)() noexcept = nullptr; ///< Nested struct, enum or flags.
    };

    /** @brief Marks members without a cooked field. */
    inline constexpr u32 NO_COOKED_FIELD = ~u32{0};

    /** @brief Description of a field, or of a named enum or flags value. */
    struct MemberDescription {
        StringView              name;
        const ValueDescription* type;                    ///< Type of the field, or the underlying type of an enum.
        StringView              initial{};               ///< Default as written in the schema. Empty if none.
        StringView              attributes{};            ///< Comma-separated attributes in alphabetical order.
        StringView              documentation{};         ///< Lines of the documentation comment.
        usize                   offset              = 0; ///< Bytes from the start of the editable struct.
        u32                     cooked_field        = NO_COOKED_FIELD; ///< Index in the loading table.
        bool                    contains_asset_refs = false; ///< Holds asset references directly or in nested values.
        bool                    editor_only         = false; ///< Absent from cooked data.
        bool                    on_demand           = false; ///< The referenced asset is not loaded automatically.
    };

    /** @brief Description of a schema type for tools and the editor. */
    struct Description {
        StringView                    name;             ///< Full schema name.
        StringView                    kind;             ///< Schema keyword, such as `asset`.
        StringView                    attributes{};     ///< Comma-separated attributes in alphabetical order.
        StringView                    documentation{};  ///< Lines of the documentation comment.
        Span<const MemberDescription> members{};        ///< Members in schema order.
        bool             contains_asset_refs = false;   ///< Holds asset references directly or in nested values.
        const ObjectOps* object              = nullptr; ///< Null for enums and flags.
        const schema::Type& (*cooked)() noexcept;       ///< Loading table of the cooked form.
    };

    /** @brief Return the description of an editable type. Defined by its generated header. */
    template<typename T>
    [[nodiscard]] const Description& description_of() noexcept;

} // namespace wmoge::schema_tools

#endif // WG_ENABLE_NON_RETAIL
