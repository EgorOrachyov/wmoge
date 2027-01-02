// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/scene_test/fixture_source.generated.hpp>
#include <wmoge/scene_tools/scene_compiler.hpp>
#include <wmoge/scene_tools/scene_document.hpp>
#include <wmoge/world/object_id.hpp>

#include <gtest/gtest.h>

#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace wmoge::scene_test {

    using namespace scene_tools;
    using serialization_tools::Diagnostics;

    [[nodiscard]] inline asset::AssetId make_id(u8 value) {
        Uuid id;
        id.bytes[0] = value;
        id.bytes[6] = 0x40;
        return asset::AssetId(id);
    }

    [[nodiscard]] inline std::string to_text(asset::AssetId id) {
        constexpr char DIGITS[] = "0123456789abcdef";
        std::string    text;
        for (usize i = 0; i < 16; ++i) {
            if (i == 4 || i == 6 || i == 8 || i == 10) {
                text += '-';
            }

            text += DIGITS[id.uuid().bytes[i] >> 4];
            text += DIGITS[id.uuid().bytes[i] & 15];
        }

        return text;
    }

    /** @brief Return the text of a UUID with a certain first byte. */
    [[nodiscard]] inline std::string id_text(u8 value) {
        return to_text(make_id(value));
    }

    [[nodiscard]] inline std::string object_text(u8 file, std::initializer_list<u64> path) {
        const auto id = world::make_object_id(make_id(file).uuid(), {path.begin(), path.size()});
        return to_text(asset::AssetId(id.uuid()));
    }

    /** @brief Return an asset file with the given data, which is indented by two spaces. */
    [[nodiscard]] inline std::string make_file(SceneFileKind kind, u8 id, const std::string& data) {
        return "type: " + std::string(get_type_name(kind)) + "\nid: " + id_text(id) + "\nversion: 1\ndata:\n" + data;
    }

    inline void add_components(ComponentRegistry& registry) {
        Diagnostics diagnostics;
        ASSERT_TRUE(registry.add<MeshSource>(diagnostics));
        ASSERT_TRUE(registry.add<Light>(diagnostics));
        ASSERT_TRUE(registry.add<DoorSource>(diagnostics));
        ASSERT_TRUE(registry.add<Trigger>(diagnostics));
        ASSERT_TRUE(registry.add<Usable>(diagnostics));
    }

    /** @brief Gives access to compiled components by entity. */
    class EntityReader {
    public:
        explicit EntityReader(const world::EntityDataSource& data) noexcept
            : m_data(data) {}

        [[nodiscard]] u32 get_count() const {
            u32 count = 0;
            for (const world::EntityBlockSource& block : m_data.blocks) {
                count += block.entity_count;
            }

            return count;
        }

        [[nodiscard]] bool has(u32 entity, StringView component) const {
            u32 row = entity;
            return find(row, component) != nullptr;
        }

        /** @brief Return the cooked component of an entity, counted from zero. References are one-based indices. */
        template<typename T>
        [[nodiscard]] T get(u32 entity) const {
            T                                         value{};
            u32                                       row    = entity;
            const world::ComponentColumnSource* const column = find(row, T::NAME);
            EXPECT_NE(column, nullptr) << T::NAME;
            if (column) {
                std::memcpy(static_cast<void*>(&value), column->values.data() + row * sizeof(T), sizeof(T));
            }

            return value;
        }

        /** @brief Return the entities that have a component. */
        [[nodiscard]] std::vector<u32> find_all(StringView component) const {
            std::vector<u32> entities;
            for (u32 i = 0; i < get_count(); ++i) {
                if (has(i, component)) {
                    entities.push_back(i);
                }
            }

            return entities;
        }

    private:
        [[nodiscard]] const world::ComponentColumnSource* find(u32& row, StringView component) const {
            for (const world::EntityBlockSource& block : m_data.blocks) {
                if (row >= block.entity_count) {
                    row -= block.entity_count;
                    continue;
                }

                for (const world::ComponentColumnSource& column : block.columns) {
                    if (column.type == component) {
                        return &column;
                    }
                }

                return nullptr;
            }

            return nullptr;
        }

    private:
        const world::EntityDataSource& m_data;
    };

} // namespace wmoge::scene_test
