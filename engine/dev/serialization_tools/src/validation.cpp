// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization_tools/validation.hpp>

#include "scalar_internal.hpp"

#include <wmoge/reflection/attributes.hpp>

#include <algorithm>
#include <cmath>

namespace wmoge::serialization_tools {

    using namespace reflection;

    namespace {

        /** @brief Walks an object and checks each value. */
        class Validator {
        public:
            explicit Validator(Diagnostics& diagnostics)
                : m_diagnostics(&diagnostics) {}

            void check(ObjectView object) {
                for (const MemberDescription& member : object.type().members) {
                    const usize length = m_path.size();
                    if (length) {
                        m_path += '.';
                    }

                    m_path += member.name;
                    const ValueView value = object.field(member);
                    for (const Attribute& attribute : parse_attributes(member.attributes)) {
                        check_attribute(value, attribute);
                    }

                    check(value);
                    m_path.resize(length);
                }
            }

        private:
            void check(ValueView value) {
                switch (value.kind()) {
                    case ValueKind::Float:
                        if (!std::isfinite(value.get_float())) {
                            fail("expected a finite number");
                        }

                        break;
                    case ValueKind::Math:
                    case ValueKind::FixedArray:
                    case ValueKind::Array: {
                        const usize length = m_path.size();
                        for (usize i = 0; i < value.size(); ++i) {
                            m_path += '[' + std::to_string(i) + ']';
                            check(value.element(i));
                            m_path.resize(length);
                        }

                        break;
                    }
                    case ValueKind::String:
                    case ValueKind::StringId:
                    case ValueKind::FixedString:
                        if (!is_utf8(value.get_text())) {
                            fail("expected UTF-8 text");
                        }

                        break;
                    case ValueKind::Enum:
                    case ValueKind::Flags:
                        check_named_value(value);
                        break;
                    case ValueKind::Struct:
                        check(value.object());
                        break;
                    case ValueKind::Optional:
                        if (value.has_value()) {
                            check(value.value());
                        }

                        break;
                    default:
                        break;
                }
            }

            void check_named_value(ValueView value) {
                const auto members = value.type().target().members;
                if (value.kind() == ValueKind::Flags) {
                    u64 known = 0;
                    for (const MemberDescription& member : members) {
                        known |= get_member_value(member);
                    }

                    if (value.get_integer() & ~known) {
                        fail("unknown bits of " + std::string(value.type().name));
                    }
                } else if (std::none_of(members.begin(), members.end(), [&](const MemberDescription& member) {
                               return get_member_value(member) == value.get_integer();
                           })) {
                    fail("unknown value of " + std::string(value.type().name));
                }
            }

            void check_attribute(ValueView value, const Attribute& attribute) {
                if (attribute.name == "range") {
                    check_limits(value, attribute.args[0], attribute.args[1]);
                } else if (attribute.name == "min") {
                    check_limits(value, attribute.args[0], {});
                } else if (attribute.name == "max") {
                    check_limits(value, {}, attribute.args[0]);
                } else if (attribute.name == "max_length") {
                    const usize size  = value.kind() == ValueKind::Array || value.kind() == ValueKind::FixedArray
                                            ? value.size()
                                            : value.get_text().size();
                    const usize limit = static_cast<usize>(std::stoull(std::string(attribute.args[0])));
                    if (size > limit) {
                        fail("length " + std::to_string(size) + " exceeds " + std::to_string(limit));
                    }
                } else if (attribute.name == "required" && is_missing(value)) {
                    fail("a value is required");
                }
            }

            /** @brief Compare in the declared type, because f64 cannot represent all 64-bit integers. */
            void check_limits(ValueView value, StringView minimum, StringView maximum) {
                const ValueDescription& type = value.type();
                if (type.kind == ValueKind::Math) {
                    for (usize i = 0; i < value.size(); ++i) {
                        check_limits(value.element(i), minimum, maximum);
                    }

                    return;
                }

                std::string text;
                bool        below = false;
                bool        above = false;
                if (type.kind == ValueKind::Float) {
                    const f64 number = value.get_float();
                    f64       limit  = 0;
                    below            = parse_float(minimum, type, limit) && number < limit;
                    above            = parse_float(maximum, type, limit) && number > limit;
                    text             = format_float(number, type);
                } else {
                    const u64  number  = value.get_integer();
                    const auto is_less = [&](u64 a, u64 b) {
                        return type.kind == ValueKind::Signed ? static_cast<i64>(a) < static_cast<i64>(b) : a < b;
                    };
                    u64 limit = 0;
                    below     = parse_integer(minimum, type, limit) && is_less(number, limit);
                    above     = parse_integer(maximum, type, limit) && is_less(limit, number);
                    text      = format_integer(number, type);
                }

                if (below) {
                    fail(text + " is less than " + std::string(minimum));
                } else if (above) {
                    fail(text + " is greater than " + std::string(maximum));
                }
            }

            [[nodiscard]] static bool is_missing(ValueView value) {
                switch (value.kind()) {
                    case ValueKind::Asset:
                    case ValueKind::Entity:
                    case ValueKind::Object:
                    case ValueKind::Uuid:
                        return !value.get_id();
                    case ValueKind::Optional:
                        return !value.has_value();
                    case ValueKind::Array:
                        return !value.size();
                    case ValueKind::String:
                    case ValueKind::FixedString:
                        return value.get_text().empty();
                    default:
                        return false;
                }
            }

            void fail(std::string message) { m_diagnostics->add(0, m_path, std::move(message)); }

        private:
            Diagnostics* m_diagnostics;
            std::string  m_path;
        };

    } // namespace

    bool validate(ObjectView object, Diagnostics& diagnostics) {
        const usize count = diagnostics.items.size();
        Validator(diagnostics).check(object);
        return diagnostics.items.size() == count;
    }

} // namespace wmoge::serialization_tools
