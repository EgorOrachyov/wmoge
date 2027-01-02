// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/save/save_snapshot.hpp>
#include <wmoge/save/save_writer.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization/byte_reader.hpp>

namespace wmoge::save {

    /**
     * @brief Finds the values of a section by their names, in any order.
     *
     * Missing values and values of an unsuitable type leave the target unchanged. Only the latter are logged. Numbers
     * are converted if the new type can hold every old value. Damaged data sets the status, which fails the load.
     */
    class SaveReader {
    public:
        /** @brief The memory receives structs, strings and arrays. */
        SaveReader(Span<const byte> data, SaveMemory& memory, SaveAssets* assets = nullptr) noexcept
            : m_data(data),
              m_memory(memory),
              m_assets(assets) {}

        SaveReader(const SaveReader&)            = delete;
        SaveReader& operator=(const SaveReader&) = delete;

        /** @brief Return whether the value was found. */
        template<SimpleValue T>
        bool read(StringId name, T& value) noexcept {
            return read_named(name, detail::SIMPLE_VALUE<T>, &value);
        }

        /** @brief Return the text or an empty view. It is valid until `decode` returns. */
        [[nodiscard]] WG_ENGINE_API StringView read_text(StringId name) noexcept;

        /** @brief Return the bytes or an empty span. They are valid until `decode` returns. */
        [[nodiscard]] WG_ENGINE_API Span<const byte> read_bytes(StringId name) noexcept;

        /** @brief Replace the saved fields of a struct without strings and arrays. Return whether it was found. */
        template<typename T>
        bool read_struct(StringId name, T& value) noexcept {
            return read_struct(name, schema::type_of<T>().save, &value);
        }

        /** @brief Return a struct whose other fields have their defaults, or null. It is valid until `decode` returns. */
        template<typename T>
        [[nodiscard]] const T* read_struct(StringId name) noexcept {
            return static_cast<const T*>(read_struct(name, schema::type_of<T>().save));
        }

        /** @brief Return all structs of an array or an empty span. They are valid until `decode` returns. */
        template<typename T>
        [[nodiscard]] Span<const T> read_structs(StringId name) noexcept {
            const Structs structs = read_structs(name, schema::type_of<T>().save);
            return {static_cast<const T*>(structs.data), structs.count};
        }

        // The same for types that are known only by their tables.
        WG_ENGINE_API bool read_struct(StringId name, const schema::SaveTable* table, void* value) noexcept;
        [[nodiscard]] WG_ENGINE_API const void* read_struct(StringId name, const schema::SaveTable* table) noexcept;

        /** @brief CorruptData for damaged data and OutOfMemory without space for structs, strings or arrays. */
        [[nodiscard]] Status get_status() const noexcept { return m_status; }

    private:
        using ByteReader = serialization::ByteReader;

        struct Structs {
            const void* data  = nullptr;
            u32         count = 0;
        };

        [[nodiscard]] WG_ENGINE_API Structs read_structs(StringId name, const schema::SaveTable* table) noexcept;
        WG_ENGINE_API bool read_named(StringId name, const schema::SaveValue& value, void* target) noexcept;

        /** @brief Continue with the value of this name, or return false. */
        [[nodiscard]] bool find(StringId name, ByteReader& reader) noexcept;
        void skip_value(ByteReader& reader) noexcept;

        // Consume one stored value. Return false and keep the target if it does not fit.
        bool read_value(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept;
        bool read_enum(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept;
        bool read_flags(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept;
        bool read_math(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept;
        bool read_asset(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept;
        bool read_optional(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept;
        bool read_text(ByteReader& reader, byte* target) noexcept;
        bool read_array(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept;
        void read_fields(ByteReader& reader, const schema::SaveTable& table, byte* target) noexcept;

        [[nodiscard]] Span<const byte> read_sized(ByteReader& reader) noexcept;

        /** @brief Return elements with their defaults. The array contains `count` elements or fails. */
        [[nodiscard]] byte* create_elements(const schema::SaveValue& element, u32 count) noexcept;
        void read_elements(ByteReader& reader, const schema::SaveValue& element, byte* target, u32 count) noexcept;
        void check(const ByteReader& reader) noexcept;

    private:
        Span<const byte> m_data;
        SaveMemory&      m_memory;
        SaveAssets*      m_assets;
        usize            m_position = 0; ///< Behind the last value found, because values are mostly read in order.
        Status           m_status;
    };

} // namespace wmoge::save
