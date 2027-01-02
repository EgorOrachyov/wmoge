// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/reflection/key_builder.hpp>

#include <bit>

namespace wmoge::reflection {

    void KeyBuilder::add(u64 value) {
        for (u32 shift = 0; shift < 64; shift += 8) {
            m_data.push_back(static_cast<byte>(value >> shift));
        }
    }

    void KeyBuilder::add(StringView text) {
        add(std::as_bytes(Span<const char>(text.data(), text.size())));
    }

    void KeyBuilder::add(Span<const byte> data) {
        add(u64{data.size()});
        m_data.insert(m_data.end(), data.begin(), data.end());
    }

    void KeyBuilder::add(const Fingerprint& fingerprint) {
        const Span<const byte> data = std::as_bytes(Span<const u8>(fingerprint));
        m_data.insert(m_data.end(), data.begin(), data.end());
    }

    void KeyBuilder::add(ObjectView object) {
        add(object.type().name);
        add(u64{object.type().members.size()});
        for (const MemberDescription& member : object.type().members) {
            add(member.name);
            add(object.field(member));
        }
    }

    void KeyBuilder::add(ValueView value) {
        switch (value.kind()) {
            case ValueKind::Bool:
                add(u64{value.get_bool()});
                break;
            case ValueKind::Signed:
            case ValueKind::Unsigned:
            case ValueKind::Enum:
            case ValueKind::Flags:
                add(value.get_integer());
                break;
            case ValueKind::Float:
                add(std::bit_cast<u64>(value.get_float()));
                break;
            case ValueKind::String:
            case ValueKind::StringId:
            case ValueKind::FixedString:
                add(value.get_text());
                break;
            case ValueKind::Struct:
                add(value.object());
                break;
            case ValueKind::Asset:
            case ValueKind::Entity:
            case ValueKind::Object:
            case ValueKind::Uuid:
                add(std::bit_cast<Fingerprint>(value.get_id()));
                break;
            case ValueKind::Math:
            case ValueKind::Array:
            case ValueKind::FixedArray:
                add(u64{value.size()});
                for (usize i = 0; i < value.size(); ++i) {
                    add(value.element(i));
                }

                break;
            case ValueKind::Optional:
                add(u64{value.has_value()});
                if (value.has_value()) {
                    add(value.value());
                }

                break;
        }
    }

} // namespace wmoge::reflection
