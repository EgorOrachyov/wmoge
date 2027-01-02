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
#include <wmoge/core/uuid.hpp>
#include <wmoge/save/save_buffer.hpp>
#include <wmoge/schema/schema.hpp>

#include <concepts>
#include <type_traits>

namespace wmoge::save {

    /** @brief Numbers, bool, StringId, Uuid and persistent IDs, which are stored without a schema. */
    template<typename T>
    concept SimpleValue = std::is_arithmetic_v<T> || std::same_as<T, StringId> || std::same_as<T, Uuid>
                          || std::same_as<T, schema::ObjectId>;

    namespace detail {

        /** @brief Describe a value without a schema. */
        template<SimpleValue T>
        inline constexpr schema::SaveValue SIMPLE_VALUE{
            .kind      = std::same_as<T, bool>         ? schema::SaveKind::Bool
                         : std::same_as<T, StringId>   ? schema::SaveKind::StringId
                         : !std::is_arithmetic_v<T>    ? schema::SaveKind::Uuid
                         : std::is_floating_point_v<T> ? schema::SaveKind::Float
                         : std::is_signed_v<T>         ? schema::SaveKind::Signed
                                                       : schema::SaveKind::Unsigned,
            .size      = sizeof(T),
            .alignment = alignof(T),
        };

    } // namespace detail

    /**
     * @brief Appends named values to a buffer. Names must be unique within a section or struct.
     *
     * Structs must come from SaveSnapshot, or contain no asset references. After a failure nothing more is written.
     */
    class SaveWriter {
    public:
        explicit SaveWriter(SaveBuffer& buffer) noexcept
            : m_buffer(buffer) {}

        SaveWriter(const SaveWriter&)            = delete;
        SaveWriter& operator=(const SaveWriter&) = delete;

        template<SimpleValue T>
        void write(StringId name, const T& value) noexcept {
            write_named(name, detail::SIMPLE_VALUE<T>, &value);
        }

        WG_ENGINE_API void write_text(StringId name, StringView text) noexcept;
        WG_ENGINE_API void write_bytes(StringId name, Span<const byte> bytes) noexcept;

        /** @brief Write all fields with the attribute `save`. */
        template<typename T>
        void write_struct(StringId name, const T& value) noexcept {
            write_struct(name, schema::type_of<T>().save, &value);
        }

        template<typename T>
        void write_structs(StringId name, Span<const T> values) noexcept {
            write_structs(name, schema::type_of<T>().save, values.data(), values.size());
        }

        /** @brief Write a struct whose type is known only by its table. */
        WG_ENGINE_API void write_struct(StringId name, const schema::SaveTable* table, const void* value) noexcept;

        WG_ENGINE_API void
        write_structs(StringId name, const schema::SaveTable* table, const void* values, usize count) noexcept;

        [[nodiscard]] Status get_status() const noexcept { return m_status; }

    private:
        WG_ENGINE_API void write_named(StringId name, const schema::SaveValue& value, const void* source) noexcept;
        void write_value(const schema::SaveValue& value, const byte* source) noexcept;
        void write_values(const schema::SaveValue& element, const byte* source, u32 count) noexcept;
        void write_flags(const schema::SaveValue& value, const byte* source) noexcept;
        void write_fields(const schema::SaveTable& table, const byte* source) noexcept;
        void write_sized(Span<const byte> bytes) noexcept;
        void write_raw(const void* source, usize size) noexcept;

        template<typename T>
        void write_raw(const T& value) noexcept {
            write_raw(&value, sizeof(T));
        }

        /** @brief Reserve the size of a value whose contents follow. */
        [[nodiscard]] usize begin_size() noexcept;
        void end_size(usize position) noexcept;

    private:
        SaveBuffer& m_buffer;
        Status      m_status;
    };

} // namespace wmoge::save
