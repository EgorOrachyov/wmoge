// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization_tools/cooking.hpp>

#include <wmoge/core/string_id.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization_tools/validation.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::serialization_tools {

    using namespace reflection;

    namespace {

        /** @brief Largest block that a 32-bit size and relative offsets support. */
        constexpr usize MAX_BLOCK_SIZE = usize{1} << 31;

        /** @brief Writes values into a growing block. New bytes are zero, which also clears all padding. */
        class BlockWriter {
        public:
            BlockWriter(const EntityFinder& find_entity, std::vector<byte>& block, Diagnostics& diagnostics)
                : m_find_entity(find_entity),
                  m_block(&block),
                  m_diagnostics(&diagnostics) {}

            void write(ObjectView object) {
                collect_assets(object);

                const schema::Type& type = object.type().cooked();
                const usize         root = sizeof(schema::BlockHeader) + m_assets.size() * sizeof(schema::AssetRecord);
                m_block->resize(root + type.size);
                write_fields(root, type.fields, object);

                if (m_block->size() > MAX_BLOCK_SIZE) {
                    m_diagnostics->add(0, {}, "the cooked data exceeds 2 GiB");
                    return;
                }

                store(
                    0,
                    schema::BlockHeader{
                        .type        = type.id,
                        .layout      = type.layout,
                        .size        = static_cast<u32>(m_block->size()),
                        .alignment   = type.alignment,
                        .asset_count = static_cast<u32>(m_assets.size()),
                        .reserved    = 0
                    }
                );
                for (usize i = 0; i < m_assets.size(); ++i) {
                    store(sizeof(schema::BlockHeader) + i * sizeof(schema::AssetRecord), m_assets[i]);
                }
            }

        private:
            void collect_assets(ObjectView object) {
                visit_asset_refs(object, [&](const AssetRefField& field) {
                    if (field.is_editor_only()) {
                        return;
                    }

                    const auto it = find_asset(field.asset_id());
                    if (it == m_assets.end()) {
                        m_assets.push_back({field.asset_id(), field.asset_type()});
                    } else if (it->type != field.asset_type()) {
                        m_diagnostics->add(0, field.path(), "the asset is also referenced as another type");
                    }
                });
            }

            [[nodiscard]] std::vector<schema::AssetRecord>::iterator find_asset(const Uuid& id) {
                return std::find_if(m_assets.begin(), m_assets.end(), [&](const schema::AssetRecord& asset) {
                    return asset.id == id;
                });
            }

            /** @brief Write the cooked fields of a struct in their order, which also orders the payloads. */
            void write_fields(usize base, Span<const schema::Field> fields, ObjectView object) {
                for (usize i = 0; i < fields.size(); ++i) {
                    for (const MemberDescription& member : object.type().members) {
                        if (member.cooked_field != i) {
                            continue;
                        }

                        const usize length = m_path.size();
                        if (length) {
                            m_path += '.';
                        }

                        m_path += member.name;
                        write_value(base + fields[i].offset, fields[i], object.field(member));
                        m_path.resize(length);
                        break;
                    }
                }
            }

            void write_value(usize at, const schema::Field& field, ValueView value) {
                switch (value.kind()) {
                    case ValueKind::Bool:
                        store(at, static_cast<u8>(value.get_bool()));
                        break;
                    case ValueKind::Signed:
                    case ValueKind::Unsigned:
                    case ValueKind::Float:
                    case ValueKind::Math:
                    case ValueKind::Enum:
                    case ValueKind::Flags:
                        std::memcpy(m_block->data() + at, value.data(), field.size);
                        break;
                    case ValueKind::StringId:
                        store(at, StringId::from_string(value.get_text()));
                        break;
                    case ValueKind::FixedString: {
                        const StringView text = value.get_text();
                        store(at, text.size());
                        std::memcpy(m_block->data() + at + sizeof(usize), text.data(), text.size());
                        break;
                    }
                    case ValueKind::String: {
                        const StringView text  = value.get_text();
                        const usize      start = reserve(at, text.size(), field.children.front());
                        if (!text.empty()) {
                            std::memcpy(m_block->data() + start, text.data(), text.size());
                        }

                        break;
                    }
                    case ValueKind::Struct:
                        write_fields(at, field.children, value.object());
                        break;
                    case ValueKind::Asset:
                        if (value.get_id()) {
                            store(at, static_cast<u64>(find_asset(value.get_id()) - m_assets.begin()) + 1);
                        }

                        break;
                    case ValueKind::Entity:
                        write_entity(at, value.get_id());
                        break;
                    case ValueKind::Object:
                    case ValueKind::Uuid:
                        store(at, value.get_id());
                        break;
                    case ValueKind::Array:
                    case ValueKind::FixedArray: {
                        const schema::Field& element = field.children.front();
                        const usize          count   = value.size();
                        const usize start  = value.kind() == ValueKind::Array ? reserve(at, count, element) : at;
                        const usize length = m_path.size();
                        for (usize i = 0; i < count; ++i) {
                            m_path += '[' + std::to_string(i) + ']';
                            write_value(start + i * element.size, element, value.element(i));
                            m_path.resize(length);
                        }

                        break;
                    }
                    case ValueKind::Optional:
                        if (value.has_value()) {
                            const schema::Field& child = field.children.front();
                            write_value(at, child, value.value());
                            store(at + child.size, u8{1});
                        }

                        break;
                }
            }

            void write_entity(usize at, const Uuid& id) {
                if (!id) {
                    return;
                }

                const u64 number = m_find_entity(id);
                if (!number) {
                    m_diagnostics->add(0, m_path, "the entity is not part of the scene");
                    return;
                }

                store(at, number);
            }

            /** @brief Append an empty range for an array, store its position and return its start. */
            [[nodiscard]] usize reserve(usize at, usize count, const schema::Field& element) {
                if (!count) {
                    return 0;
                }

                const usize start = (m_block->size() + element.alignment - 1) / element.alignment * element.alignment;
                m_block->resize(start + count * element.size);
                store(at, schema::CookedArray<byte>{static_cast<u32>(count), static_cast<u32>(start - at)});
                return start;
            }

            template<typename T>
            void store(usize at, const T& value) {
                std::memcpy(m_block->data() + at, &value, sizeof(T));
            }

        private:
            const EntityFinder&              m_find_entity;
            std::vector<byte>*               m_block;
            Diagnostics*                     m_diagnostics;
            std::vector<schema::AssetRecord> m_assets; ///< In the order of their first reference.
            std::string                      m_path;
        };

    } // namespace

    bool
    cook_object(ObjectView object, Span<const Uuid> entities, std::vector<byte>& out_block, Diagnostics& diagnostics) {
        const auto find = [&](const Uuid& id) {
            const auto it = std::find(entities.begin(), entities.end(), id);
            return it != entities.end() ? static_cast<u64>(it - entities.begin()) + 1 : 0;
        };
        return cook_component(object, find, out_block, diagnostics);
    }

    bool cook_component(
        ObjectView          object,
        const EntityFinder& find_entity,
        std::vector<byte>&  out_block,
        Diagnostics&        diagnostics
    ) {
        out_block.clear();
        if (!diagnostics.empty() || !validate(object, diagnostics)) {
            return false;
        }

        BlockWriter(find_entity, out_block, diagnostics).write(object);
        if (!diagnostics.empty()) {
            out_block.clear();
        }

        return diagnostics.empty();
    }

} // namespace wmoge::serialization_tools
