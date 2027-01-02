// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>

/** @brief Export generated functions from the engine DLL. Empty in standalone tools and tests. */
#if defined(wmoge_engine_EXPORTS)
    #define WG_SCHEMA_EXPORT WG_ENGINE_API
#else
    #define WG_SCHEMA_EXPORT
#endif

namespace wmoge::schema {

    /** @brief Array inside a cooked block. Access it in place and never copy it out of the block. */
    template<typename T>
    struct CookedArray {
        u32 count  = 0; ///< Number of elements.
        u32 offset = 0; ///< Bytes from this object to the first element. Zero if empty.

        [[nodiscard]] auto begin() const noexcept { return view().begin(); }
        [[nodiscard]] auto end() const noexcept { return view().end(); }

        /** @brief Return the elements, which live as long as the block. */
        [[nodiscard]] Span<const T> view() const noexcept {
            if (!count) {
                return {};
            }

            return {reinterpret_cast<const T*>(reinterpret_cast<const byte*>(this) + offset), count};
        }
    };

    /** @brief UTF-8 text inside a cooked block, without a terminator. */
    using CookedString = CookedArray<char>;

    /** @brief Inline value that may be absent. */
    template<typename T>
    struct Optional {
        T  value{};
        u8 present = 0; ///< One if the value is set, otherwise zero.
    };

    /** @brief One-based index before resolution, typed handle afterwards. Zero is null. */
    template<typename T>
    class AssetRef {
    public:
        AssetRef() noexcept = default;

        /** @brief Refer to an object created by code. */
        explicit AssetRef(Handle<T> handle) noexcept
            : m_handle(handle) {}

        [[nodiscard]] Handle<T> handle() const noexcept { return m_handle; }

    private:
        Handle<T> m_handle;
    };

    /** @brief Tag of references to entities in the same scene. */
    struct Entity;

    /** @brief Reference to an entity, resolved like an asset reference. */
    using EntityRef = AssetRef<Entity>;

    /** @brief Tag of objects that keep their identity in all sessions. */
    struct Object;

    /** @brief Permanent identity of an object in a scene. Nothing resolves it when data is loaded. */
    using ObjectId = PersistentId<Object>;

    static_assert(sizeof(ObjectId) == 16 && alignof(ObjectId) == 1);
    static_assert(sizeof(AssetRef<void>) == 8 && sizeof(CookedString) == 8);

    /** @brief Links the class of an asset to its schema. Generated with members `Desc` and `TYPE` for every asset. */
    template<typename T>
    struct AssetTraits;

    /** @brief Start of every cooked block, followed by the asset records and the root value. */
    struct BlockHeader {
        StringId type;        ///< Full name of the root type.
        u64      layout;      ///< Layout hash of the root type.
        u32      size;        ///< Bytes in the entire block.
        u32      alignment;   ///< Alignment of the root type.
        u32      asset_count; ///< Number of asset records.
        u32      reserved;    ///< Always zero.
    };

    /** @brief Asset referenced by a block. Each asset is listed once. */
    struct AssetRecord {
        Uuid     id;
        StringId type; ///< Full name of the asset type.
    };

    static_assert(sizeof(BlockHeader) == 32 && sizeof(AssetRecord) == 24);

    /** @brief Storage of a field, which selects how the loader checks and patches it. */
    enum class Kind : u8 {
        Value,       ///< Plain bytes without checks.
        FixedString, ///< Inline FixedString.
        Record,      ///< Nested struct.
        Array,       ///< CookedArray or CookedString.
        Fixed,       ///< Inline array of fixed length.
        Optional,    ///< Inline Optional.
        Asset,       ///< Typed AssetRef.
        Entity,      ///< EntityRef.
    };

    /** @brief Trusted static loading instruction of one field. */
    struct Field {
        Kind              kind;
        u32               offset;     ///< Bytes from the start of the parent.
        u32               size;       ///< Inline bytes.
        u32               alignment;  ///< Inline alignment.
        u32               count = 0;  ///< Length of a fixed array or capacity of a fixed string.
        StringId          target{};   ///< Full name of the referenced, nested or enum type, if any.
        Span<const Field> children{}; ///< Fields of a record, or the single element of a container.
    };

    /** @brief Named value of an enum setting. */
    struct EnumValue {
        StringView name;
        StringView value; ///< Decimal integer.
    };

    /** @brief Description of one settings field. */
    struct Setting {
        StringView            name;
        StringView            type;         ///< Schema type, or the underlying type of an enum.
        u32                   offset;       ///< Bytes from the start of the settings struct.
        StringView            minimum{};    ///< Exact decimal limit, which avoids rounding. Empty if unbounded.
        StringView            maximum{};    ///< Exact decimal limit or text length. Empty if unbounded.
        u32                   capacity = 0; ///< Maximum bytes of a string, otherwise zero.
        StringView            caption{};    ///< Name for people. Empty without one.
        StringView            unit{};       ///< Unit of the value, such as "m". Empty without one.
        bool                  user = false; ///< Players may change the value.
        bool                  live = false; ///< Changes take effect while running. Numbers have both limits.
        Span<const EnumValue> values{};     ///< Allowed values of an enum, otherwise empty.
    };

    /** @brief Settings section stored in one struct. */
    struct SettingsTable {
        StringView          section;
        Span<const Setting> fields;         ///< Fields in schema order.
        void (*initialize)(void*) noexcept; ///< Construct the struct with its defaults in raw storage.
    };

    /** @brief How save games store a value. */
    enum class SaveKind : u8 {
        Bool,
        Signed,
        Unsigned,
        Float,
        Enum,  ///< By the name of its value.
        Flags, ///< By the names of the set bits.
        StringId,
        Uuid,   ///< Uuid or ObjectId.
        Math,   ///< A fixed number of equal numbers.
        String, ///< CookedString.
        Asset,  ///< AssetRef, stored by the ID of the asset.
        Struct,
        Array,      ///< CookedArray.
        FixedArray, ///< Inline array.
        Optional,   ///< Inline Optional.
    };

    /** @brief Name of an enum value or bit. */
    struct SaveName {
        StringId name;
        u64      value;
    };

    struct SaveTable;

    /** @brief Description of a saved value. */
    struct SaveValue {
        SaveKind             kind;
        u32                  size; ///< Inline bytes.
        u32                  alignment;
        u32                  count = 0;         ///< Elements of a fixed array or numbers of a math type.
        StringId             target{};          ///< Full name of the asset type.
        Span<const SaveName> names{};           ///< All values of an enum or flags.
        const SaveValue*     element = nullptr; ///< Of a container or math type.
        const SaveTable*     table   = nullptr; ///< All fields of a struct.
    };

    /** @brief Saved field, found by its name. */
    struct SaveField {
        StringId         name;
        StringId         old_name{}; ///< Name in older saves.
        u32              offset;     ///< Bytes from the start of the struct.
        const SaveValue* value;
    };

    /** @brief Fields of a struct that belong in save games. */
    struct SaveTable {
        Span<const SaveField> fields{};
        u32                   size; ///< Of the whole struct.
        u32                   alignment;
        bool                  has_assets = false; ///< Contains asset references.
        bool                  has_arrays = false; ///< Contains strings or arrays outside of the struct.
        void (*initialize)(void*) noexcept;       ///< Construct the struct with its defaults in raw storage.
    };

    /** @brief Loading table of one generated type. */
    struct Type {
        StringId             id;     ///< Hash of the full schema name.
        u64                  layout; ///< Hash of names, types and offsets, including nested types.
        u32                  size;
        u32                  alignment;
        Span<const Field>    fields{};           ///< Fields ordered by offset.
        const SettingsTable* settings = nullptr; ///< Null unless the type holds settings.
        const SaveTable*     save     = nullptr; ///< Fields with the attribute `save`. Null if there are none.
    };

    /**
     * @brief Generated types of all modules, found by name.
     * The caller owns the storage and the immutable tables. Register on one thread before publishing.
     */
    class TypeRegistry {
    public:
        explicit TypeRegistry(Span<const Type*> storage) noexcept
            : m_storage(storage) {}

        TypeRegistry(const TypeRegistry&)            = delete;
        TypeRegistry& operator=(const TypeRegistry&) = delete;

        /** @brief Register all types or leave the registry unchanged. */
        [[nodiscard]] WG_ENGINE_API Status add(Span<const Type> types) noexcept;

        /** @brief Register all tables of a module or leave the registry unchanged. */
        [[nodiscard]] WG_ENGINE_API Status add_module(Span<const Span<const Type>> tables) noexcept;

        /** @brief Reject all further registrations. */
        void freeze() noexcept { m_frozen = true; }

        /** @brief Return the registered types in registration order. */
        [[nodiscard]] Span<const Type* const> types() const noexcept { return m_storage.first(m_count); }

        /** @brief Return the type with this name, or null if it is not registered. */
        [[nodiscard]] WG_ENGINE_API const Type* find(StringId id) const noexcept;

    private:
        Span<const Type*> m_storage;
        usize             m_count  = 0;
        bool              m_frozen = false;
    };

    /** @brief Handle bits that replace indices. Supply only live handles from the issuing pools. */
    struct Bindings {
        Span<const u64> assets;   ///< In the order of the asset records.
        Span<const u64> entities; ///< In scene order.
    };

    /**
     * @brief Validate a block of any registered type, then resolve its references in place.
     * On failure the block is unchanged and the root is null. On success publish only const views.
     */
    [[nodiscard]] WG_ENGINE_API Status
    load(Span<byte> block, const TypeRegistry& registry, Bindings bindings, const void*& out_root) noexcept;

    /** @brief Return the loading table of a generated type. Defined by the owning module. */
    template<typename T>
    [[nodiscard]] const Type& type_of() noexcept;

    namespace detail {

        /** @brief Load a block whose root type is known. */
        [[nodiscard]] WG_ENGINE_API Status
        load_typed(Span<byte> block, const Type& type, Bindings bindings, const void*& out_root) noexcept;

    } // namespace detail

    /** @brief Load a block with a known root type in caller-owned storage. Needs no registry. */
    template<typename T>
    [[nodiscard]] Result<const T*> open_block(Span<byte> block, Bindings bindings = {}) noexcept {
        const void*  root   = nullptr;
        const Status status = detail::load_typed(block, type_of<T>(), bindings, root);
        if (!status) {
            return status;
        }

        return static_cast<const T*>(root);
    }

} // namespace wmoge::schema
