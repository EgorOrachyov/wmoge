// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/reflection/object_view.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/reflection/attributes.hpp>

#include <charconv>
#include <cstring>
#include <string>

namespace wmoge::reflection {

    namespace {

        [[nodiscard]] bool is_text(ValueKind kind) noexcept {
            return kind == ValueKind::String || kind == ValueKind::StringId || kind == ValueKind::FixedString;
        }

        [[nodiscard]] bool is_id(ValueKind kind) noexcept {
            return kind == ValueKind::Asset || kind == ValueKind::Entity || kind == ValueKind::Object
                   || kind == ValueKind::Uuid;
        }

        [[nodiscard]] bool is_integer(ValueKind kind) noexcept {
            return kind == ValueKind::Signed || kind == ValueKind::Unsigned || kind == ValueKind::Enum
                   || kind == ValueKind::Flags;
        }

        [[nodiscard]] bool is_signed(const ValueDescription& type) noexcept {
            return type.kind == ValueKind::Signed
                   || (type.kind == ValueKind::Enum && type.target().members.front().type->kind == ValueKind::Signed);
        }

    } // namespace

    bool ValueView::get_bool() const noexcept {
        WG_ASSERT(kind() == ValueKind::Bool);
        return m_bits ? m_bits->get_bit(m_data, m_index) : *static_cast<const bool*>(m_data);
    }

    void ValueView::set_bool(bool value) const noexcept {
        WG_ASSERT(kind() == ValueKind::Bool);
        if (m_bits) {
            m_bits->set_bit(m_data, m_index, value);
        } else {
            *static_cast<bool*>(m_data) = value;
        }
    }

    u64 ValueView::get_integer() const noexcept {
        WG_ASSERT(is_integer(kind()));
        u64 value = 0;
        std::memcpy(&value, m_data, m_type->size);
        const u32 unused = static_cast<u32>(64 - m_type->size * 8);
        return is_signed(*m_type) ? static_cast<u64>(static_cast<i64>(value << unused) >> unused) : value;
    }

    void ValueView::set_integer(u64 value) const noexcept {
        WG_ASSERT(is_integer(kind()));
        std::memcpy(m_data, &value, m_type->size);
    }

    f64 ValueView::get_float() const noexcept {
        WG_ASSERT(kind() == ValueKind::Float);
        return m_type->size == sizeof(f32) ? f64{*static_cast<const f32*>(m_data)} : *static_cast<const f64*>(m_data);
    }

    void ValueView::set_float(f64 value) const noexcept {
        WG_ASSERT(kind() == ValueKind::Float);
        if (m_type->size == sizeof(f32)) {
            *static_cast<f32*>(m_data) = static_cast<f32>(value);
        } else {
            *static_cast<f64*>(m_data) = value;
        }
    }

    StringView ValueView::get_text() const noexcept {
        WG_ASSERT(is_text(kind()));
        if (kind() == ValueKind::FixedString) {
            // Every FixedString starts with its size, followed by its bytes.
            usize size = 0;
            std::memcpy(&size, m_data, sizeof(size));
            return {static_cast<const char*>(m_data) + sizeof(size), size};
        }

        return *static_cast<const std::string*>(m_data);
    }

    bool ValueView::set_text(StringView text) const {
        WG_ASSERT(is_text(kind()));
        if (kind() == ValueKind::FixedString) {
            const usize size = text.size();
            if (size > m_type->count) {
                return false;
            }

            char* const bytes = static_cast<char*>(m_data) + sizeof(size);
            std::memmove(bytes, text.data(), size);
            std::memset(bytes + size, 0, m_type->size - sizeof(size) - size);
            std::memcpy(m_data, &size, sizeof(size));
            return true;
        }

        *static_cast<std::string*>(m_data) = std::string(text);
        return true;
    }

    Uuid ValueView::get_id() const noexcept {
        WG_ASSERT(is_id(kind()));
        Uuid id;
        std::memcpy(&id, m_data, sizeof(id));
        return id;
    }

    void ValueView::set_id(const Uuid& id) const noexcept {
        WG_ASSERT(is_id(kind()));
        std::memcpy(m_data, &id, sizeof(id));
    }

    usize ValueView::size() const noexcept {
        WG_ASSERT(kind() == ValueKind::Array || kind() == ValueKind::FixedArray || kind() == ValueKind::Math);
        return m_type->array ? m_type->array->size(m_data) : m_type->count;
    }

    ValueView ValueView::element(usize index) const noexcept {
        WG_ASSERT(index < size());
        const ValueDescription& type = *m_type->element;
        if (!m_type->array) {
            return {static_cast<byte*>(m_data) + index * type.size, type};
        }

        if (m_type->array->element) {
            return {m_type->array->element(m_data, index), type};
        }

        ValueView bit(m_data, type);
        bit.m_bits  = m_type->array;
        bit.m_index = index;
        return bit;
    }

    void ValueView::resize(usize count) const {
        WG_ASSERT(kind() == ValueKind::Array);
        m_type->array->resize(m_data, count);
    }

    bool ValueView::has_value() const noexcept {
        WG_ASSERT(kind() == ValueKind::Optional);
        return m_type->optional->value(m_data) != nullptr;
    }

    ValueView ValueView::value() const noexcept {
        WG_ASSERT(has_value());
        return {m_type->optional->value(m_data), *m_type->element};
    }

    ValueView ValueView::emplace() const {
        WG_ASSERT(kind() == ValueKind::Optional);
        return {m_type->optional->emplace(m_data), *m_type->element};
    }

    void ValueView::reset() const {
        WG_ASSERT(kind() == ValueKind::Optional);
        m_type->optional->reset(m_data);
    }

    ObjectView ValueView::object() const noexcept {
        WG_ASSERT(kind() == ValueKind::Struct);
        return {m_data, m_type->target()};
    }

    ValueView ObjectView::field(const MemberDescription& member) const noexcept {
        return {static_cast<byte*>(m_data) + member.offset, *member.type};
    }

    void ObjectView::reset() const {
        m_type->object->reset(m_data);
    }

    OwnedObject::OwnedObject(const Description& type)
        : m_view(type.object->create(), type) {}

    OwnedObject::~OwnedObject() {
        m_view.type().object->destroy(m_view.data());
    }

    const MemberDescription* find_member(const Description& type, StringView name) {
        for (const MemberDescription& member : type.members) {
            if (member.name == name) {
                return &member;
            }
        }

        for (const MemberDescription& member : type.members) {
            for (const Attribute& attribute : parse_attributes(member.attributes)) {
                if (attribute.name == "was" && unquote(attribute.args.front()) == name) {
                    return &member;
                }
            }
        }

        return nullptr;
    }

    u64 get_member_value(const MemberDescription& member) noexcept {
        const char* const begin = member.initial.data();
        const char* const end   = begin + member.initial.size();
        if (member.initial.starts_with('-')) {
            i64 value = 0;
            std::from_chars(begin, end, value);
            return static_cast<u64>(value);
        }

        u64 value = 0;
        std::from_chars(begin, end, value);
        return value;
    }

    bool is_equal(ValueView a, ValueView b) noexcept {
        WG_ASSERT(&a.type() == &b.type() || a.type().name == b.type().name);
        switch (a.kind()) {
            case ValueKind::Bool:
                return a.get_bool() == b.get_bool();
            case ValueKind::String:
            case ValueKind::StringId:
            case ValueKind::FixedString:
                return a.get_text() == b.get_text();
            case ValueKind::Struct:
                for (const MemberDescription& member : a.object().type().members) {
                    if (!is_equal(a.object().field(member), b.object().field(member))) {
                        return false;
                    }
                }

                return true;
            case ValueKind::Array:
            case ValueKind::FixedArray:
                if (a.size() != b.size()) {
                    return false;
                }

                for (usize i = 0; i < a.size(); ++i) {
                    if (!is_equal(a.element(i), b.element(i))) {
                        return false;
                    }
                }

                return true;
            case ValueKind::Optional:
                return a.has_value() == b.has_value() && (!a.has_value() || is_equal(a.value(), b.value()));
            case ValueKind::Signed:
            case ValueKind::Unsigned:
            case ValueKind::Float:
            case ValueKind::Math:
            case ValueKind::Enum:
            case ValueKind::Flags:
            case ValueKind::Asset:
            case ValueKind::Entity:
            case ValueKind::Object:
            case ValueKind::Uuid:
                return std::memcmp(a.data(), b.data(), a.type().size) == 0;
        }

        return false;
    }

    namespace {

        void visit(ValueView value, std::string& path, const ValueVisitor& visitor);

        void visit(ObjectView object, std::string& path, const ValueVisitor& visitor) {
            for (const MemberDescription& member : object.type().members) {
                const usize length = path.size();
                path += length ? "." : "";
                path += member.name;
                visit(object.field(member), path, visitor);
                path.resize(length);
            }
        }

        void visit(ValueView value, std::string& path, const ValueVisitor& visitor) {
            switch (value.kind()) {
                case ValueKind::Struct:
                    visit(value.object(), path, visitor);
                    break;
                case ValueKind::Optional:
                    if (value.has_value()) {
                        visit(value.value(), path, visitor);
                    }

                    break;
                case ValueKind::Array:
                case ValueKind::FixedArray:
                    for (usize i = 0; i < value.size(); ++i) {
                        const usize length = path.size();
                        path += '[' + std::to_string(i) + ']';
                        visit(value.element(i), path, visitor);
                        path.resize(length);
                    }

                    break;
                default:
                    visitor(value, path);
                    break;
            }
        }

    } // namespace

    void visit_values(ObjectView object, const ValueVisitor& visitor) {
        std::string path;
        visit(object, path, visitor);
    }

} // namespace wmoge::reflection
