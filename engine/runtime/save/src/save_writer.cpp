// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/save/save_writer.hpp>

#include <wmoge/core/assert.hpp>

#include <cstring>
#include <limits>

#include "save_values_internal.hpp"

namespace wmoge::save {

    using detail::Tag;

    void SaveWriter::write_text(StringId name, StringView text) noexcept {
        write_raw(name);
        write_raw(Tag::Text);
        write_sized(std::as_bytes(Span<const char>(text.data(), text.size())));
    }

    void SaveWriter::write_bytes(StringId name, Span<const byte> bytes) noexcept {
        write_raw(name);
        write_raw(Tag::Bytes);
        write_sized(bytes);
    }

    void SaveWriter::write_struct(StringId name, const schema::SaveTable* table, const void* value) noexcept {
        WG_VERIFY(table, "The type has no fields with the attribute `save`");
        write_raw(name);
        write_fields(*table, static_cast<const byte*>(value));
    }

    void
    SaveWriter::write_structs(StringId name, const schema::SaveTable* table, const void* values, usize count) noexcept {
        WG_VERIFY(table, "The type has no fields with the attribute `save`");
        if (count > std::numeric_limits<u32>::max()) {
            m_status = StatusCode::Overflow;
            return;
        }

        write_raw(name);
        write_values(
            {.kind = schema::SaveKind::Struct, .size = table->size, .alignment = table->alignment, .table = table},
            static_cast<const byte*>(values),
            static_cast<u32>(count)
        );
    }

    void SaveWriter::write_named(StringId name, const schema::SaveValue& value, const void* source) noexcept {
        write_raw(name);
        write_value(value, static_cast<const byte*>(source));
    }

    void SaveWriter::write_value(const schema::SaveValue& value, const byte* source) noexcept {
        switch (value.kind) {
            case schema::SaveKind::Bool:
                write_raw(Tag::Bool);
                write_raw(source, 1);
                break;
            case schema::SaveKind::Signed:
            case schema::SaveKind::Unsigned:
            case schema::SaveKind::Float:
                write_raw(detail::get_number_tag(value.kind, value.size));
                write_raw(source, value.size);
                break;
            case schema::SaveKind::Enum: {
                u64 bits = 0;
                std::memcpy(&bits, source, value.size);
                StringId name; // Null for a value without a name. It loads as the default.
                for (const schema::SaveName& item : value.names) {
                    if (std::memcmp(&item.value, &bits, value.size) == 0) {
                        name = item.name;
                        break;
                    }
                }

                write_raw(Tag::Enum);
                write_raw(name);
                break;
            }
            case schema::SaveKind::Flags:
                write_flags(value, source);
                break;
            case schema::SaveKind::StringId:
                write_raw(Tag::StringId);
                write_raw(source, sizeof(StringId));
                break;
            case schema::SaveKind::Uuid:
                write_raw(Tag::Uuid);
                write_raw(source, sizeof(Uuid));
                break;
            case schema::SaveKind::Math:
                write_raw(Tag::Math);
                write_raw(detail::get_number_tag(value.element->kind, value.element->size));
                write_raw(static_cast<u8>(value.count));
                write_raw(source, value.size);
                break;
            case schema::SaveKind::String: {
                const auto text = detail::load<schema::CookedString>(source);
                write_raw(Tag::Text);
                write_sized({source + text.offset, text.count});
                break;
            }
            case schema::SaveKind::Asset: {
                const auto* const id = reinterpret_cast<const Uuid*>(detail::load<u64>(source));
                write_raw(Tag::Asset);
                write_raw(id ? *id : Uuid{});
                break;
            }
            case schema::SaveKind::Struct:
                write_fields(*value.table, source);
                break;
            case schema::SaveKind::Array: {
                const auto array = detail::load<schema::CookedString>(source);
                write_values(*value.element, source + array.offset, array.count);
                break;
            }
            case schema::SaveKind::FixedArray:
                write_values(*value.element, source, value.count);
                break;
            case schema::SaveKind::Optional:
                if (detail::load<u8>(source + value.element->size)) {
                    write_value(*value.element, source);
                } else {
                    write_raw(Tag::Empty);
                }

                break;
        }
    }

    void SaveWriter::write_values(const schema::SaveValue& element, const byte* source, u32 count) noexcept {
        write_raw(Tag::Array);
        const usize position = begin_size();
        write_raw(count);
        for (u32 i = 0; i < count && m_status; ++i) {
            write_value(element, source + usize{i} * element.size);
        }

        end_size(position);
    }

    void SaveWriter::write_flags(const schema::SaveValue& value, const byte* source) noexcept {
        u64 bits = 0;
        std::memcpy(&bits, source, value.size);
        const auto is_set = [&](const schema::SaveName& item) {
            return item.value && (bits & item.value) == item.value;
        };
        u32 count = 0;
        for (const schema::SaveName& item : value.names) {
            count += is_set(item);
        }

        write_raw(Tag::Flags);
        write_raw(count);
        for (const schema::SaveName& item : value.names) {
            if (is_set(item)) {
                write_raw(item.name);
            }
        }
    }

    void SaveWriter::write_fields(const schema::SaveTable& table, const byte* source) noexcept {
        write_raw(Tag::Struct);
        const usize position = begin_size();
        for (const schema::SaveField& field : table.fields) {
            write_named(field.name, *field.value, source + field.offset);
        }

        end_size(position);
    }

    void SaveWriter::write_sized(Span<const byte> bytes) noexcept {
        if (bytes.size() > std::numeric_limits<u32>::max()) {
            m_status = StatusCode::Overflow;
            return;
        }

        write_raw(static_cast<u32>(bytes.size()));
        write_raw(bytes.data(), bytes.size());
    }

    void SaveWriter::write_raw(const void* source, usize size) noexcept {
        if (!m_status || !size) {
            return;
        }

        byte* const target = m_buffer.grow(size);
        if (!target) {
            m_status = StatusCode::OutOfMemory;
            return;
        }

        std::memcpy(target, source, size);
    }

    usize SaveWriter::begin_size() noexcept {
        const usize position = m_buffer.size();
        write_raw(u32{0});
        return position;
    }

    void SaveWriter::end_size(usize position) noexcept {
        if (!m_status) {
            return;
        }

        const usize size = m_buffer.size() - position - sizeof(u32);
        if (size > std::numeric_limits<u32>::max()) {
            m_status = StatusCode::Overflow;
            return;
        }

        detail::store(m_buffer.bytes().data() + position, static_cast<u32>(size));
    }

} // namespace wmoge::save
