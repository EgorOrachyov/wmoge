// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/handle.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/uuid.hpp>

// Generated functions can also live in standalone tools and tests, outside the engine DLL.
#if defined(wmoge_engine_EXPORTS)
    #define WG_SCHEMA_EXPORT WG_ENGINE_API
#else
    #define WG_SCHEMA_EXPORT
#endif

namespace wmoge::schema {
    /** @brief Relative views must be accessed in place, never copied out of the block. */
    template<typename T>
    struct CookedArray {
        u32 count{};
        u32 offset{};
        [[nodiscard]] auto begin() const noexcept { return view().begin(); }
        [[nodiscard]] auto end() const noexcept { return view().end(); }

        [[nodiscard]] Span<const T> view() const noexcept {
            if (!count) {
                return {};
            }
            return {reinterpret_cast<const T*>(reinterpret_cast<const byte*>(this) + offset), count};
        }
    };
    using CookedString = CookedArray<char>;

    template<typename T>
    struct Optional {
        T  value{};
        u8 present{};
    };

    /** @brief One-based index before resolution, typed handle afterwards. Zero is null. */
    template<typename T>
    class AssetRef {
    public:
        [[nodiscard]] Handle<T> handle() const noexcept { return m_handle; }

    private:
        Handle<T> m_handle{};
    };

    struct Entity;
    using EntityRef = AssetRef<Entity>;
    static_assert(sizeof(AssetRef<void>) == 8 && sizeof(CookedString) == 8);

    struct BlockHeader {
        StringId type;
        u64      layout;
        u32      size;
        u32      alignment;
        u32      asset_count;
        u32      reserved;
    };

    struct AssetRecord {
        Uuid     id;
        StringId type;
    };
    static_assert(sizeof(BlockHeader) == 32 && sizeof(AssetRecord) == 24);

    enum class Kind : u8 {
        Value,
        FixedString,
        Record,
        Array,
        Fixed,
        Optional,
        Asset,
        Entity,
    };

    /** @brief Trusted static loading instructions. Containers point to a single element instruction. */
    struct Field {
        Kind              kind;
        u32               offset;
        u32               size;
        u32               alignment;
        u32               count{};
        StringId          target{};
        Span<const Field> children{};
    };

    struct EnumValue {
        StringView name;
        StringView value;
    };

    /** @brief Exact decimal limits avoid rounding full-width integer bounds. Empty means unbounded. */
    struct Setting {
        StringView            name;
        StringView            type;
        u32                   offset;
        StringView            minimum;
        StringView            maximum;
        u32                   capacity;
        bool                  user;
        Span<const EnumValue> values;
    };

    struct SettingsTable {
        StringView          section;
        Span<const Setting> fields;
        void (*initialize)(void*) noexcept;
    };

    struct Type {
        StringId             id;
        u64                  layout;
        u32                  size;
        u32                  alignment;
        Span<const Field>    fields;
        const SettingsTable* settings{};
    };

    /** @brief Caller owns storage and immutable tables. Register on one thread before publishing. */
    class TypeRegistry {
    public:
        explicit TypeRegistry(Span<const Type*> storage) noexcept
            : m_storage(storage) {}
        TypeRegistry(const TypeRegistry&)            = delete;
        TypeRegistry& operator=(const TypeRegistry&) = delete;
        [[nodiscard]] WG_ENGINE_API Status add(Span<const Type> types) noexcept;
        /** @brief Register all tables in a module or leave the registry unchanged. */
        [[nodiscard]] WG_ENGINE_API Status add_module(Span<const Span<const Type>> tables) noexcept;
        void freeze() noexcept { m_frozen = true; }
        [[nodiscard]] Span<const Type* const> types() const noexcept { return m_storage.first(m_count); }
        [[nodiscard]] WG_ENGINE_API const Type* find(StringId id) const noexcept;

    private:
        Span<const Type*> m_storage;
        usize             m_count{};
        bool              m_frozen{};
    };

    /** @brief Handle bits in asset list and scene order. Supply only live handles from the issuing pools. */
    struct Bindings {
        Span<const u64> assets;
        Span<const u64> entities;
    };

    /** @brief Validate before patching. On failure bytes are untouched. On success publish only const views. */
    [[nodiscard]] WG_ENGINE_API Status
    load(Span<byte> block, const TypeRegistry& registry, Bindings bindings, const void*& root) noexcept;

    /** @brief Defined by the owning module for each generated type. */
    template<typename T>
    [[nodiscard]] const Type& type_of() noexcept;

    namespace detail {
        [[nodiscard]] WG_ENGINE_API Status
        load_typed(Span<byte> block, const Type& type, Bindings bindings, const void*& root) noexcept;
    } // namespace detail

    /** @brief Open a known root in caller-owned storage without requiring an application registry. */
    template<typename T>
    [[nodiscard]] Result<const T*> open_block(Span<byte> block, Bindings bindings = {}) noexcept {
        const void*  root{};
        const Status status = detail::load_typed(block, type_of<T>(), bindings, root);
        if (!status) {
            return status;
        }
        return static_cast<const T*>(root);
    }
} // namespace wmoge::schema
