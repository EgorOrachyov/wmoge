// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/save/save_reader.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>

#include <algorithm>
#include <cstring>

#include "log_internal.hpp"
#include "save_values_internal.hpp"

namespace wmoge::save {

    using detail::Tag;

    namespace {

        /** @brief Store a number if its new type can hold every value of the old one. */
        bool store_number(Tag from, const byte* source, Tag to, byte* target) noexcept {
            const u32 from_size = detail::get_number_size(from);
            const u32 to_size   = detail::get_number_size(to);
            if (from == to) {
                std::memcpy(target, source, to_size);
                return true;
            }

            if (detail::is_float(from)) {
                if (from != Tag::F32 || to != Tag::F64) {
                    return false;
                }

                detail::store(target, f64{detail::load<f32>(source)});
                return true;
            }

            const bool is_signed = detail::is_signed_number(from);
            const bool is_valid =
                to_size > from_size && (!is_signed || detail::is_signed_number(to) || detail::is_float(to));
            if (!is_valid) {
                return false;
            }

            u64 bits = 0;
            std::memcpy(&bits, source, from_size);
            const u32 shift = 64 - from_size * 8;
            const i64 value = is_signed ? static_cast<i64>(bits << shift) >> shift : static_cast<i64>(bits);
            if (to == Tag::F32) {
                detail::store(target, static_cast<f32>(value));
            } else if (to == Tag::F64) {
                detail::store(target, static_cast<f64>(value));
            } else {
                std::memcpy(target, &value, to_size);
            }

            return true;
        }

        void initialize(const schema::SaveValue& value, byte* target) noexcept {
            if (value.kind == schema::SaveKind::Struct) {
                value.table->initialize(target);
            } else if (value.kind == schema::SaveKind::FixedArray) {
                for (u32 i = 0; i < value.count; ++i) {
                    initialize(*value.element, target + usize{i} * value.element->size);
                }
            } else {
                std::memset(target, 0, value.size);
            }
        }

        const schema::SaveField* find_field(const schema::SaveTable& table, StringId name, usize expected) noexcept {
            if (expected < table.fields.size() && table.fields[expected].name == name) {
                return &table.fields[expected];
            }

            for (const schema::SaveField& field : table.fields) {
                if (field.name == name) {
                    return &field;
                }
            }

            for (const schema::SaveField& field : table.fields) {
                if (field.old_name && field.old_name == name) {
                    return &field;
                }
            }

            return nullptr;
        }

    } // namespace

    StringView SaveReader::read_text(StringId name) noexcept {
        ByteReader reader(m_data);
        if (!find(name, reader) || static_cast<Tag>(reader.read_u8()) != Tag::Text) {
            return {};
        }

        const Span<const byte> text = read_sized(reader);
        check(reader);
        return {reinterpret_cast<const char*>(text.data()), text.size()};
    }

    Span<const byte> SaveReader::read_bytes(StringId name) noexcept {
        ByteReader reader(m_data);
        if (!find(name, reader) || static_cast<Tag>(reader.read_u8()) != Tag::Bytes) {
            return {};
        }

        const Span<const byte> bytes = read_sized(reader);
        check(reader);
        return m_status ? bytes : Span<const byte>{};
    }

    bool SaveReader::read_struct(StringId name, const schema::SaveTable* table, void* value) noexcept {
        WG_VERIFY(table, "The type has no fields with the attribute `save`");
        WG_VERIFY(!table->has_arrays, "Strings and arrays need a struct in the memory of the reader");
        return read_named(
            name,
            {.kind = schema::SaveKind::Struct, .size = table->size, .alignment = table->alignment, .table = table},
            value
        );
    }

    const void* SaveReader::read_struct(StringId name, const schema::SaveTable* table) noexcept {
        WG_VERIFY(table, "The type has no fields with the attribute `save`");
        const schema::SaveValue value{
            .kind      = schema::SaveKind::Struct,
            .size      = table->size,
            .alignment = table->alignment,
            .table     = table,
        };
        ByteReader reader(m_data);
        if (!find(name, reader)) {
            return nullptr;
        }

        byte* const target = create_elements(value, 1);
        return target && read_named(name, value, target) ? target : nullptr;
    }

    SaveReader::Structs SaveReader::read_structs(StringId name, const schema::SaveTable* table) noexcept {
        WG_VERIFY(table, "The type has no fields with the attribute `save`");
        const schema::SaveValue element{
            .kind      = schema::SaveKind::Struct,
            .size      = table->size,
            .alignment = table->alignment,
            .table     = table,
        };
        const schema::SaveValue value{
            .kind      = schema::SaveKind::Array,
            .size      = sizeof(schema::CookedString),
            .alignment = alignof(schema::CookedString),
            .element   = &element,
        };
        auto* const array = static_cast<byte*>(m_memory.allocate(value.size, value.alignment));
        if (!array) {
            m_status = StatusCode::OutOfMemory;
            return {};
        }

        detail::store(array, schema::CookedString{});
        if (!read_named(name, value, array)) {
            return {};
        }

        const auto contents = detail::load<schema::CookedString>(array);
        return {contents.count ? array + contents.offset : nullptr, contents.count};
    }

    bool SaveReader::read_named(StringId name, const schema::SaveValue& value, void* target) noexcept {
        ByteReader reader(m_data);
        if (!find(name, reader)) {
            return false;
        }

        const bool is_read = read_value(reader, value, static_cast<byte*>(target));
        check(reader);
        if (!is_read && m_status) {
            WG_LOG_WARNING(LOG_SAVE, "saved value {} has an unsuitable type", name);
        }

        return is_read && m_status.is_ok();
    }

    bool SaveReader::find(StringId name, ByteReader& reader) noexcept {
        if (!m_status) {
            return false;
        }

        const usize start = m_position;
        static_cast<void>(reader.read_bytes(start));
        for (bool is_wrapped = false;;) {
            if (!reader.remaining() || (is_wrapped && reader.position() >= start)) {
                if (is_wrapped || !start) {
                    return false;
                }

                reader     = ByteReader(m_data);
                is_wrapped = true;
                continue;
            }

            const StringId found = reader.read_string_id();
            ByteReader     value = reader;
            skip_value(reader);
            check(reader);
            if (!m_status) {
                return false;
            }

            if (found == name) {
                m_position = reader.position();
                reader     = value;
                return true;
            }
        }
    }

    void SaveReader::skip_value(ByteReader& reader) noexcept {
        const auto tag  = static_cast<Tag>(reader.read_u8());
        usize      size = detail::get_number_size(tag);
        switch (tag) {
            case Tag::Empty:
                break;
            case Tag::Bool:
                size = 1;
                break;
            case Tag::Enum:
            case Tag::StringId:
                size = sizeof(StringId);
                break;
            case Tag::Uuid:
            case Tag::Asset:
                size = sizeof(Uuid);
                break;
            case Tag::Flags:
                size = usize{reader.read_u32()} * sizeof(StringId);
                break;
            case Tag::Math: {
                const u32 number = detail::get_number_size(static_cast<Tag>(reader.read_u8()));
                size             = usize{number} * reader.read_u8();
                if (!number) {
                    m_status = StatusCode::CorruptData;
                }

                break;
            }
            case Tag::Text:
            case Tag::Bytes:
            case Tag::Struct:
            case Tag::Array:
                size = reader.read_u32();
                break;
            default:
                if (!size) {
                    m_status = StatusCode::CorruptData;
                }

                break;
        }

        static_cast<void>(reader.read_bytes(size));
    }

    bool SaveReader::read_value(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept {
        const ByteReader start     = reader;
        const auto       tag       = static_cast<Tag>(reader.read_u8());
        const auto       copy_same = [&](Tag expected) {
            if (tag != expected) {
                return false;
            }

            const Span<const byte> source = reader.read_bytes(value.size);
            if (source.empty()) {
                return false;
            }

            std::memcpy(target, source.data(), source.size());
            return true;
        };

        bool is_read = false;
        switch (value.kind) {
            case schema::SaveKind::Bool:
                if (tag == Tag::Bool) {
                    detail::store(target, reader.read_u8() != 0);
                    is_read = true;
                }

                break;
            case schema::SaveKind::Signed:
            case schema::SaveKind::Unsigned:
            case schema::SaveKind::Float: {
                const u32              size   = detail::get_number_size(tag);
                const Span<const byte> source = reader.read_bytes(size);
                is_read = !source.empty()
                          && store_number(tag, source.data(), detail::get_number_tag(value.kind, value.size), target);
                break;
            }
            case schema::SaveKind::Enum:
                is_read = tag == Tag::Enum && read_enum(reader, value, target);
                break;
            case schema::SaveKind::Flags:
                is_read = tag == Tag::Flags && read_flags(reader, value, target);
                break;
            case schema::SaveKind::StringId:
                is_read = copy_same(Tag::StringId);
                break;
            case schema::SaveKind::Uuid:
                is_read = copy_same(Tag::Uuid);
                break;
            case schema::SaveKind::Math:
                is_read = tag == Tag::Math && read_math(reader, value, target);
                break;
            case schema::SaveKind::String:
                is_read = tag == Tag::Text && read_text(reader, target);
                break;
            case schema::SaveKind::Asset:
                is_read = tag == Tag::Asset && read_asset(reader, value, target);
                break;
            case schema::SaveKind::Struct:
                if (tag == Tag::Struct) {
                    ByteReader fields(read_sized(reader));
                    read_fields(fields, *value.table, target);
                    is_read = true;
                }

                break;
            case schema::SaveKind::Array:
            case schema::SaveKind::FixedArray:
                is_read = tag == Tag::Array && read_array(reader, value, target);
                break;
            case schema::SaveKind::Optional: {
                reader = start;
                return read_optional(reader, value, target);
            }
        }

        if (!is_read) {
            check(reader);
            reader = start;
            skip_value(reader);
        }

        check(reader);
        return is_read && m_status.is_ok();
    }

    bool SaveReader::read_enum(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept {
        const StringId name = reader.read_string_id();
        for (const schema::SaveName& item : value.names) {
            if (item.name == name) {
                std::memcpy(target, &item.value, value.size);
                return true;
            }
        }

        return false;
    }

    bool SaveReader::read_flags(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept {
        const u32 count = reader.read_u32();
        u64       bits  = 0;
        for (u32 i = 0; i < count && reader.status(); ++i) {
            const StringId name = reader.read_string_id();
            for (const schema::SaveName& item : value.names) {
                bits |= item.name == name ? item.value : 0; // A removed flag disappears.
            }
        }

        if (!reader.status()) {
            return false;
        }

        std::memcpy(target, &bits, value.size);
        return true;
    }

    bool SaveReader::read_math(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept {
        const auto             from   = static_cast<Tag>(reader.read_u8());
        const u32              count  = reader.read_u8();
        const u32              size   = detail::get_number_size(from);
        const Tag              to     = detail::get_number_tag(value.element->kind, value.element->size);
        const Span<const byte> source = reader.read_bytes(usize{size} * count);
        if (source.empty() || count != value.count) {
            return false;
        }

        for (u32 i = 0; i < count; ++i) {
            const usize offset = usize{i} * value.element->size;
            if (!store_number(from, source.data() + usize{i} * size, to, target + offset)) {
                return false; // All numbers have one type, so the first one decides.
            }
        }

        return true;
    }

    bool SaveReader::read_asset(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept {
        const Uuid id = reader.read_uuid();
        if (!reader.status()) {
            return false;
        }

        const u64 handle = id && m_assets ? m_assets->get_handle(value.target, id) : 0;
        if (id && !handle) {
            WG_LOG_WARNING(LOG_SAVE, "a saved asset of type {} no longer exists", value.target);
        }

        detail::store(target, handle);
        return true;
    }

    bool SaveReader::read_optional(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept {
        ByteReader peek       = reader;
        byte*      is_present = target + value.element->size;
        if (static_cast<Tag>(peek.read_u8()) == Tag::Empty && peek.status()) {
            reader = peek;
            initialize(*value.element, target);
            detail::store(is_present, u8{0});
            return true;
        }

        if (!detail::load<u8>(is_present)) {
            initialize(*value.element, target);
        }

        if (!read_value(reader, *value.element, target)) {
            return false;
        }

        detail::store(is_present, u8{1});
        return true;
    }

    bool SaveReader::read_text(ByteReader& reader, byte* target) noexcept {
        const Span<const byte> text = read_sized(reader);
        if (!reader.status()) {
            return false;
        }

        schema::CookedString result;
        if (!text.empty()) {
            void* const copy = m_memory.allocate(text.size(), 1);
            if (!copy) {
                m_status = StatusCode::OutOfMemory;
                return false;
            }

            std::memcpy(copy, text.data(), text.size());
            result = {.count = static_cast<u32>(text.size()), .offset = detail::get_offset(target, copy)};
        }

        detail::store(target, result);
        return true;
    }

    bool SaveReader::read_array(ByteReader& reader, const schema::SaveValue& value, byte* target) noexcept {
        ByteReader elements(read_sized(reader));
        const u32  count = elements.read_u32();
        if (!elements.status() || count > elements.remaining()) { // Every element has at least a tag.
            m_status = StatusCode::CorruptData;
            return false;
        }

        if (value.kind == schema::SaveKind::FixedArray) {
            if (count > value.count) {
                WG_LOG_WARNING(LOG_SAVE, "a saved array has {} elements, only {} fit", count, value.count);
            }

            read_elements(elements, *value.element, target, std::min(count, value.count));
            return true;
        }

        schema::CookedString result;
        if (count) {
            byte* const data = create_elements(*value.element, count);
            if (!data) {
                return false;
            }

            read_elements(elements, *value.element, data, count);
            result = {.count = count, .offset = detail::get_offset(target, data)};
        }

        detail::store(target, result);
        return true;
    }

    void SaveReader::read_fields(ByteReader& reader, const schema::SaveTable& table, byte* target) noexcept {
        usize expected = 0;
        while (reader.remaining() && m_status) {
            const StringId                 name  = reader.read_string_id();
            const schema::SaveField* const field = find_field(table, name, expected);
            if (!field) {
                skip_value(reader);
                check(reader);
                continue;
            }

            expected = static_cast<usize>(field - table.fields.data()) + 1;
            if (!read_value(reader, *field->value, target + field->offset) && m_status) {
                WG_LOG_WARNING(LOG_SAVE, "saved field {} has an unsuitable type", name);
            }
        }
    }

    Span<const byte> SaveReader::read_sized(ByteReader& reader) noexcept {
        const u32 size = reader.read_u32();
        return reader.read_bytes(size);
    }

    byte* SaveReader::create_elements(const schema::SaveValue& element, u32 count) noexcept {
        auto* const data = static_cast<byte*>(m_memory.allocate(usize{count} * element.size, element.alignment));
        if (!data) {
            m_status = StatusCode::OutOfMemory;
            return nullptr;
        }

        for (u32 i = 0; i < count; ++i) {
            initialize(element, data + usize{i} * element.size);
        }

        return data;
    }

    void
    SaveReader::read_elements(ByteReader& reader, const schema::SaveValue& element, byte* target, u32 count) noexcept {
        for (u32 i = 0; i < count && m_status; ++i) {
            if (!read_value(reader, element, target + usize{i} * element.size) && m_status) {
                WG_LOG_WARNING(LOG_SAVE, "element {} of a saved array has an unsuitable type", i);
            }
        }
    }

    void SaveReader::check(const ByteReader& reader) noexcept {
        if (m_status && !reader.status()) {
            m_status = StatusCode::CorruptData;
        }
    }

} // namespace wmoge::save
