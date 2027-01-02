// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/flags.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/save/save_reader.hpp>
#include <wmoge/save/save_snapshot.hpp>
#include <wmoge/save/save_writer.hpp>
#include <wmoge/save_test/new_game.generated.hpp>
#include <wmoge/save_test/old_game.generated.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "io_test_utils.hpp"

namespace wmoge::save {

    namespace {

        namespace old_game = ::save_test::old_game;
        namespace new_game = ::save_test::new_game;

        constexpr auto OLD_KEYS =
            static_cast<old_game::Keys>((Flags(old_game::Keys::Attic) | Flags(old_game::Keys::Garden)).bits());

        /** @brief Knows two assets by the handles 10 and 20. */
        class TestAssets final : public SaveAssets {
        public:
            [[nodiscard]] Uuid get_id(StringId type, u64 handle) const noexcept override {
                EXPECT_EQ(type, "save_test.new_game.Model"_sid);
                Uuid id;
                id.bytes[15] = static_cast<u8>(handle);
                return id;
            }

            [[nodiscard]] u64 get_handle(StringId, const Uuid& id) noexcept override {
                return id.bytes[15] == removed ? 0 : id.bytes[15] + offset;
            }

            u8  removed = 0;
            u64 offset  = 0; ///< Handles change between sessions.
        };

        /** @brief Block in which cooked arrays can refer to their elements. */
        struct Block {
            Span<byte> bytes() { return std::as_writable_bytes(Span<std::max_align_t>(storage)); }

            std::max_align_t storage[1'024]{};
            usize            used = 0;

            template<typename T>
            T& create(usize count = 1) {
                used        = (used + alignof(T) - 1) & ~(alignof(T) - 1);
                T* const at = reinterpret_cast<T*>(bytes().data() + used);
                used += sizeof(T) * count;
                for (usize i = 0; i < count; ++i) {
                    std::construct_at(at + i);
                }

                return *at;
            }

            template<typename T>
            T* fill(schema::CookedArray<T>& array, u32 count) {
                T& first = create<T>(count);
                array    = {count, static_cast<u32>(reinterpret_cast<byte*>(&first) - reinterpret_cast<byte*>(&array))};
                return &first;
            }

            void fill(schema::CookedString& text, StringView value) {
                std::memcpy(fill<char>(text, static_cast<u32>(value.size())), value.data(), value.size());
            }
        };

        std::string to_text(const schema::CookedString& text) {
            return {text.begin(), text.end()};
        }

        class SaveValuesTest : public io::test::IoTest {
        protected:
            void SetUp() override {
                IoTest::SetUp();
                m_memory.set_block(m_storage.bytes());
                m_output.emplace(m_allocator);
            }

            void TearDown() override {
                m_output.reset();
                IoTest::TearDown();
            }

            old_game::Player& create_player() {
                auto& player    = m_block.create<old_game::Player>();
                player.health   = 200;
                player.speed    = 0.5f;
                player.offset   = -300;
                player.position = {1.0f, 2.0f, 3.0f};
                player.weather  = old_game::Weather::Fog;
                player.keys     = OLD_KEYS;
                player.old_name = "marie"_sid;
                player.changed  = 77;
                player.limits   = {1, 2, 3, 4};
                player.target   = {.value = 60'000, .present = 1};
                player.unsaved  = 123;
                Uuid parent;
                parent.bytes[0] = 5;
                player.parent   = schema::ObjectId(parent);
                m_block.fill(player.title, "Night");
                auto* const items = m_block.fill(player.items, 2);
                items[0].count    = 3;
                m_block.fill(items[0].name, "Key");
                m_block.fill(items[1].name, "Lamp");
                m_block.fill(player.removed, 1)->count = 9;
                return player;
            }

            /** @brief Copy and write a struct like a section. */
            template<typename T>
            void write(const T& value) {
                SaveSnapshot   snapshot(m_memory, &m_assets);
                SaveWriter     writer(*m_output);
                const T* const copy = snapshot.copy_struct(value);
                ASSERT_NE(copy, nullptr);
                writer.write("before"_sid, u32{4});
                writer.write_struct("value"_sid, *copy);
                writer.write_text("after"_sid, "end");
                ASSERT_TRUE(writer.get_status());
                m_copy_size = m_memory.get_used_size();
                m_memory.reset();
            }

        protected:
            Block                     m_block;
            Block                     m_storage;
            SaveMemory                m_memory;
            TestAssets                m_assets;
            std::optional<SaveBuffer> m_output;
            usize                     m_copy_size = 0;
        };

        TEST_F(SaveValuesTest, RestoresTheSameSchema) {
            write(create_player());
            SaveReader        reader(m_output->bytes(), m_memory);
            const auto* const player = reader.read_struct<old_game::Player>("value"_sid);
            ASSERT_NE(player, nullptr);
            EXPECT_TRUE(reader.get_status());
            EXPECT_EQ(player->health, 200);
            EXPECT_EQ(player->speed, 0.5f);
            EXPECT_EQ(player->offset, -300);
            EXPECT_EQ(player->position, Vec3(1.0f, 2.0f, 3.0f));
            EXPECT_EQ(player->weather, old_game::Weather::Fog);
            EXPECT_EQ(player->keys, OLD_KEYS);
            EXPECT_EQ(player->limits[3], 4);
            EXPECT_EQ(player->target.present, 1);
            EXPECT_EQ(player->target.value, 60'000u);
            EXPECT_EQ(player->parent.uuid().bytes[0], 5);
            EXPECT_EQ(player->unsaved, 0u);
            EXPECT_EQ(to_text(player->title), "Night");
            ASSERT_EQ(player->items.count, 2u);
            EXPECT_EQ(to_text(player->items.view()[1].name), "Lamp");
            EXPECT_EQ(player->items.view()[0].count, 3);
            EXPECT_EQ(player->removed.view()[0].count, 9);
        }

        TEST_F(SaveValuesTest, NewerSchemaReadsOldData) {
            write(create_player());
            SaveReader        reader(m_output->bytes(), m_memory);
            const auto* const player = reader.read_struct<new_game::Player>("value"_sid);
            ASSERT_NE(player, nullptr);
            EXPECT_TRUE(reader.get_status());

            // Added, removed and renamed.
            EXPECT_EQ(player->added, 2.5f);
            EXPECT_EQ(player->new_name, "marie"_sid);
            EXPECT_EQ(player->unsaved, 9u);

            // Widened.
            EXPECT_EQ(player->health, 200);
            EXPECT_EQ(player->speed, 0.5);
            EXPECT_EQ(player->offset, -300.0f);
            EXPECT_EQ(player->position, Vec3d(1.0, 2.0, 3.0));
            EXPECT_EQ(player->limits[2], 3u);
            EXPECT_EQ(player->target, 60'000u);

            // By name.
            EXPECT_EQ(player->weather, new_game::Weather::Fog);
            EXPECT_EQ(player->keys, new_game::Keys::Garden);
            ASSERT_EQ(player->items.count, 2u);
            EXPECT_EQ(player->items.view()[0].count, 3u);
            EXPECT_EQ(player->items.view()[1].color, 7u);
            EXPECT_EQ(to_text(player->items.view()[0].name), "Key");

            // Not convertible.
            EXPECT_TRUE(player->changed);
#if WG_ENABLE_NON_RETAIL
            EXPECT_TRUE(has_log("has an unsuitable type"));
            EXPECT_TRUE(has_log("a saved array has 4 elements, only 3 fit"));
#endif
        }

        TEST_F(SaveValuesTest, ConvertsNumbersOnlyIfAllValuesFit) {
            SaveWriter writer(*m_output);
            writer.write("u8"_sid, u8{255});
            writer.write("i8"_sid, i8{-128});
            writer.write("u32"_sid, std::numeric_limits<u32>::max());
            writer.write("i32"_sid, std::numeric_limits<i32>::min());
            writer.write("u64"_sid, std::numeric_limits<u64>::max());
            writer.write("f64"_sid, 0.1);
            writer.write("bool"_sid, true);
            ASSERT_TRUE(writer.get_status());
            SaveReader reader(m_output->bytes(), m_memory);

            i64 wide = 0;
            EXPECT_TRUE(reader.read("u32"_sid, wide));
            EXPECT_EQ(wide, 4'294'967'295);
            EXPECT_TRUE(reader.read("i8"_sid, wide));
            EXPECT_EQ(wide, -128);
            EXPECT_FALSE(reader.read("u64"_sid, wide));
            EXPECT_FALSE(reader.read("bool"_sid, wide));
            EXPECT_FALSE(reader.read("missing"_sid, wide));
            EXPECT_EQ(wide, -128);

            u64 positive = 1;
            EXPECT_FALSE(reader.read("i8"_sid, positive));
            i8 narrow = 1;
            EXPECT_FALSE(reader.read("u8"_sid, narrow));
            f32 real = 1.0f;
            EXPECT_TRUE(reader.read("u8"_sid, real));
            EXPECT_EQ(real, 255.0f);
            EXPECT_FALSE(reader.read("i32"_sid, real));
            EXPECT_FALSE(reader.read("f64"_sid, real));
            f64 precise = 0.0;
            EXPECT_TRUE(reader.read("i32"_sid, precise));
            EXPECT_EQ(precise, -2'147'483'648.0);
            EXPECT_TRUE(reader.get_status());
        }

        TEST_F(SaveValuesTest, TranslatesAssetReferences) {
            const u64 handles[] = {10, 0, 20};
            auto&     links     = m_block.create<new_game::Links>();
            std::memcpy(static_cast<void*>(&links.model), &handles[0], sizeof(u64));
            std::memcpy(static_cast<void*>(m_block.fill(links.models, 3)), handles, sizeof(handles));
            write(links);

            m_assets.offset  = 100;
            m_assets.removed = 20;
            SaveReader        reader(m_output->bytes(), m_memory, &m_assets);
            const auto* const loaded = reader.read_struct<new_game::Links>("value"_sid);
            ASSERT_NE(loaded, nullptr);
            u64 bits = 0;
            std::memcpy(&bits, static_cast<const void*>(&loaded->model), sizeof(bits));
            EXPECT_EQ(bits, 110u);
            ASSERT_EQ(loaded->models.count, 3u);
            u64 loaded_bits[3];
            std::memcpy(loaded_bits, static_cast<const void*>(loaded->models.view().data()), sizeof(loaded_bits));
            EXPECT_EQ(loaded_bits[0], 110u);
            EXPECT_EQ(loaded_bits[1], 0u);
            EXPECT_EQ(loaded_bits[2], 0u);
#if WG_ENABLE_NON_RETAIL
            EXPECT_TRUE(has_log("no longer exists"));
#endif
            EXPECT_TRUE(reader.get_status());
        }

        TEST_F(SaveValuesTest, ReadsValuesInAnyOrder) {
            const new_game::Door doors[] = {{.speed = 3.0f, .open = true}, {.speed = 4.0f}};
            const byte           raw[]   = {byte{1}, byte{2}};
            SaveWriter           writer(*m_output);
            writer.write_structs("doors"_sid, Span<const new_game::Door>{doors});
            writer.write_bytes("raw"_sid, raw);
            writer.write_text("text"_sid, "hello");
            writer.write("id"_sid, "a"_sid);

            SaveReader reader(m_output->bytes(), m_memory);
            StringId   id;
            EXPECT_TRUE(reader.read("id"_sid, id));
            EXPECT_EQ(id, "a"_sid);
            EXPECT_EQ(reader.read_text("text"_sid), "hello");
            EXPECT_EQ(reader.read_bytes("raw"_sid).size(), 2u);
            EXPECT_TRUE(reader.read_text("raw"_sid).empty());
            const Span<const new_game::Door> loaded = reader.read_structs<new_game::Door>("doors"_sid);
            ASSERT_EQ(loaded.size(), 2u);
            EXPECT_TRUE(loaded[0].open);
            EXPECT_EQ(loaded[0].speed, 1.5f); // Only marked fields are saved.
            EXPECT_TRUE(reader.read_structs<new_game::Door>("missing"_sid).empty());
            EXPECT_TRUE(reader.get_status());

            // In place, a struct keeps its other fields.
            m_output->clear();
            SaveWriter single(*m_output);
            single.write_struct("door"_sid, doors[0]);
            new_game::Door door{.speed = 8.0f};
            SaveReader     single_reader(m_output->bytes(), m_memory);
            EXPECT_TRUE(single_reader.read_struct("door"_sid, door));
            EXPECT_TRUE(door.open);
            EXPECT_EQ(door.speed, 8.0f);
        }

        TEST_F(SaveValuesTest, DamagedDataNeverCausesAccessOutside) {
            write(create_player());
            const std::vector<byte> original(m_output->bytes().begin(), m_output->bytes().end());
            const auto              try_read = [&](Span<const byte> data) {
                // An exact copy on the heap lets the address sanitizer find reads behind the end.
                const std::vector<byte> copy(data.begin(), data.end());
                m_memory.reset();
                SaveReader reader(copy, m_memory);
                static_cast<void>(reader.read_struct<new_game::Player>("value"_sid));
                static_cast<void>(reader.read_text("after"_sid));
                return reader.get_status();
            };
            const usize last = original.size() - 16; // Start of the last value.
            for (usize size = 0; size < original.size(); ++size) {
                const bool is_boundary = size == 0 || size == 13 || size == last; // Behind a complete value.
                EXPECT_EQ(try_read({original.data(), size}).is_ok(), is_boundary) << size;
            }

            for (usize i = 0; i < original.size(); ++i) {
                for (const u8 value : {u8{0}, u8{0x7F}, u8{0xFF}}) {
                    std::vector<byte> damaged = original;
                    damaged[i]                = static_cast<byte>(value);
                    static_cast<void>(try_read(damaged));
                }
            }
        }

        TEST_F(SaveValuesTest, ReportsExhaustedMemory) {
            const old_game::Player& player = create_player();
            write(player);
            m_memory.set_block(m_storage.bytes().first(m_copy_size - 1));
            SaveSnapshot snapshot(m_memory);
            static_cast<void>(snapshot.copy_struct(player));
            EXPECT_TRUE(m_memory.is_exhausted());
            EXPECT_TRUE(snapshot.copy_structs(Span<const old_game::Player>(&player, 1)).empty());

            m_memory.set_block(m_storage.bytes().first(16));
            SaveReader reader(m_output->bytes(), m_memory);
            EXPECT_EQ(reader.read_struct<old_game::Player>("value"_sid), nullptr);
            EXPECT_EQ(reader.get_status().get_code(), StatusCode::OutOfMemory);
        }

    } // namespace

} // namespace wmoge::save
