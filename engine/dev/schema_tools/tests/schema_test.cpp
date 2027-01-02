// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/schema_tools/compiler.hpp>
#include <wmoge/schema_tools/sample_source.generated.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <system_error>
#include <type_traits>

namespace sample {

    /** @brief Runtime asset. The generated headers must leave its name available. */
    class Texture {
    public:
        TextureDesc description;
        wmoge::u64  resource = 0;
    };

} // namespace sample

namespace wmoge::schema {

    namespace {

        constexpr auto SETTINGS_ID = StringId::from_string("sample.Settings");
        constexpr auto TEXTURE_ID  = StringId::from_string("sample.Texture");

        /** @brief Cooked settings with one slot, its label and one asset reference. */
        struct Block {
            BlockHeader          header;
            AssetRecord          asset;
            sample::SettingsDesc root;
            sample::Slot         slot;
            char                 text[4] = {'t', 'e', 's', 't'};
        };

        /** @brief Registers the fixture types and prepares a valid block. */
        class SchemaTest : public testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(register_schema_tools(m_registry));
                ASSERT_NE(m_registry.find(SETTINGS_ID), nullptr);
                m_block.header = {
                    SETTINGS_ID,
                    m_registry.find(SETTINGS_ID)->layout,
                    sizeof(Block),
                    alignof(sample::SettingsDesc),
                    1,
                    0
                };
                m_block.asset      = {Uuid{{1}}, TEXTURE_ID};
                m_block.root.slots = {
                    1,
                    offsetof(Block, slot) - offsetof(Block, root) - offsetof(sample::SettingsDesc, slots)
                };

                m_block.slot.label = {4, offsetof(Block, text) - offsetof(Block, slot)};
                const u64 index    = 1;
                std::memcpy(&m_block.slot.texture, &index, sizeof(index));
                std::memcpy(&m_block.root.owner, &index, sizeof(index));
            }

            Status bind(Block& data) {
                return load(std::as_writable_bytes(Span<Block>(&data, 1)), m_registry, {m_assets, m_entities}, m_root);
            }

        protected:
            const Type*  m_storage[16]{};
            TypeRegistry m_registry{m_storage};
            Block        m_block{};
            const void*  m_root        = nullptr;
            u64          m_assets[1]   = {0x100000008ULL};
            u64          m_entities[1] = {0x300000002ULL};
        };

        /** @brief Provides an empty directory, even if an earlier run was interrupted or failed. */
        class SchemaCompiler : public testing::Test {
        protected:
            void SetUp() override {
                remove_directory();
                ASSERT_TRUE(std::filesystem::create_directory(m_directory));
            }

            void TearDown() override { remove_directory(); }

            void remove_directory() {
                std::error_code error;
                std::filesystem::remove_all(m_directory, error);
                ASSERT_FALSE(error) << m_directory << ": " << error.message();
            }

        protected:
            const std::filesystem::path m_directory =
                std::string("schema_test_") + testing::UnitTest::GetInstance()->current_test_info()->name();
        };

        TEST_F(SchemaTest, SettingsAreAvailableBeforeServices) {
            const auto& type = type_of<sample::RendererSettings>();
            EXPECT_EQ(m_registry.find(type.id), &type);
            ASSERT_NE(type.settings, nullptr);
            const auto& table = *type.settings;
            EXPECT_EQ(table.section, "render");
            ASSERT_EQ(table.fields.size(), 5u);
            const auto& quality = table.fields[0];
            EXPECT_TRUE(quality.user);
            EXPECT_EQ(quality.offset, offsetof(sample::RendererSettings, quality));
            ASSERT_EQ(quality.values.size(), 2u);
            EXPECT_EQ(quality.values[1].name, "High");
            EXPECT_EQ(quality.values[1].value, "3");
            EXPECT_EQ(table.fields[2].minimum, "0.5");
            EXPECT_EQ(table.fields[2].maximum, "2");
            EXPECT_TRUE(table.fields[2].live);
            EXPECT_EQ(table.fields[2].caption, "Render scale");
            EXPECT_EQ(table.fields[2].unit, "x");
            EXPECT_TRUE(quality.caption.empty());
            EXPECT_FALSE(quality.live);
            EXPECT_EQ(table.fields[3].capacity, 32u);
            EXPECT_FALSE(table.fields[3].user);
            alignas(sample::RendererSettings) byte storage_bytes[sizeof(sample::RendererSettings)]{};
            table.initialize(storage_bytes);
            const auto& value = *reinterpret_cast<const sample::RendererSettings*>(storage_bytes);
            EXPECT_EQ(value.title.view(), "Night Shift");
            EXPECT_EQ(value.quality, sample::Mode::High);
            EXPECT_TRUE(value.vsync);
            EXPECT_EQ(value.max_lights, 4096u);
            Type duplicate   = type;
            duplicate.id     = StringId::from_string("plugin.Options");
            const auto count = m_registry.types().size();
            EXPECT_FALSE(m_registry.add(Span<const Type>(&duplicate, 1)));
            EXPECT_EQ(m_registry.types().size(), count);
        }

        TEST_F(SchemaTest, ComponentsCarryTheirSchemaName) {
            EXPECT_EQ(StringId::from_string(sample::Placement::NAME), type_of<sample::Placement>().id);
        }

        TEST_F(SchemaTest, SaveTablesDescribeMarkedFields) {
            EXPECT_EQ(type_of<sample::Slot>().save, nullptr);
            EXPECT_EQ(type_of<sample::Placement>().save->fields.size(), 1u);

            const SaveTable& table = *type_of<sample::Progress>().save;
            ASSERT_EQ(table.fields.size(), 4u);
            EXPECT_EQ(table.size, sizeof(sample::Progress));
            EXPECT_TRUE(table.has_assets);
            EXPECT_TRUE(table.has_arrays);

            const SaveField& mode = table.fields[0];
            EXPECT_EQ(mode.name, "mode"_sid);
            EXPECT_TRUE(mode.old_name.is_null());
            EXPECT_EQ(mode.value->kind, SaveKind::Enum);
            ASSERT_EQ(mode.value->names.size(), 2u);
            EXPECT_EQ(mode.value->names[1].name, "High"_sid);
            EXPECT_EQ(mode.value->names[1].value, 3u);

            const SaveField& mask = table.fields[1];
            EXPECT_EQ(mask.old_name, "flags"_sid);
            EXPECT_EQ(mask.offset, offsetof(sample::Progress, mask));
            EXPECT_EQ(mask.value->kind, SaveKind::Flags);
            EXPECT_EQ(mask.value->names[1].value, 2u);

            const SaveValue& slot = *table.fields[2].value->element;
            EXPECT_EQ(slot.kind, SaveKind::Struct);
            ASSERT_EQ(slot.table->fields.size(), 2u);
            EXPECT_EQ(slot.table->fields[0].value->kind, SaveKind::String);
            EXPECT_EQ(slot.table->fields[1].value->target, "sample.Texture"_sid);

            const SaveValue& position = *table.fields[3].value;
            EXPECT_EQ(position.kind, SaveKind::Optional);
            EXPECT_EQ(position.element->count, 3u);
            EXPECT_EQ(position.element->element->size, 4u);

            alignas(sample::Progress) byte storage[sizeof(sample::Progress)];
            table.initialize(storage);
            EXPECT_EQ(reinterpret_cast<const sample::Progress*>(storage)->mode, sample::Mode::High);
        }

        TEST_F(SchemaTest, BoundedStringMustFitAndTerminate) {
            const auto& type = type_of<sample::RendererSettings>();
            struct SettingsBlock {
                BlockHeader              header;
                sample::RendererSettings value;
            };

            SettingsBlock data{{type.id, type.layout, sizeof(SettingsBlock), type.alignment, 0, 0}, {}};
            auto          bytes = std::as_writable_bytes(Span<SettingsBlock>(&data, 1));
            ASSERT_TRUE(open_block<sample::RendererSettings>(bytes).status());
            auto title = bytes.subspan(offsetof(SettingsBlock, value) + offsetof(sample::RendererSettings, title));
            title[sizeof(usize) + data.value.title.size()] = byte{1};
            EXPECT_EQ(open_block<sample::RendererSettings>(bytes).status().get_code(), StatusCode::CorruptData);
            const usize oversized = data.value.title.capacity() + 1;
            std::memcpy(title.data(), &oversized, sizeof(oversized));
            EXPECT_EQ(open_block<sample::RendererSettings>(bytes).status().get_code(), StatusCode::CorruptData);
        }

        TEST_F(SchemaTest, TypedOpenRejectsWrongRootBeforeFixup) {
            auto bytes = std::as_writable_bytes(Span<Block>(&m_block, 1));
            auto wrong = open_block<sample::TextureDesc>(bytes);
            EXPECT_EQ(wrong.status().get_code(), StatusCode::VersionMismatch);
            auto result = open_block<sample::SettingsDesc>(bytes, {m_assets, m_entities});
            ASSERT_TRUE(result.status());
            EXPECT_EQ(result.value(), &m_block.root);
            EXPECT_EQ(result.value()->owner.handle().hash(), m_entities[0]);
        }

        TEST(SchemaRegistration, CapacityFailureRollsBackEarlierFiles) {
            const Type*  slots[3]{};
            TypeRegistry registry{slots};
            EXPECT_EQ(register_schema_tools(registry).get_code(), StatusCode::OutOfCapacity);
            EXPECT_TRUE(registry.types().empty());
            EXPECT_EQ(registry.find(SETTINGS_ID), nullptr);
        }

        TEST_F(SchemaTest, RegistrationIsAtomicAndFreezes) {
            static_assert(!std::is_copy_constructible_v<TypeRegistry>);
            EXPECT_FALSE(register_schema_tools(m_registry));
            Type extra{StringId::from_string("extra"), 1, 4, 4, {}};
            Type batch[] = {extra, *m_registry.find(TEXTURE_ID)};
            EXPECT_FALSE(m_registry.add(batch));
            EXPECT_EQ(m_registry.find(extra.id), nullptr);
            const Field invalid[] = {{Kind::Array, 0, 8, 4}};
            Type        broken{extra.id, 1, 8, 4, invalid};
            EXPECT_FALSE(m_registry.add(Span<const Type>(&broken, 1)));
            EXPECT_TRUE(m_registry.add(Span<const Type>(&extra, 1)));
            m_registry.freeze();
            Type another{StringId::from_string("another"), 1, 4, 4, {}};
            EXPECT_FALSE(m_registry.add(Span<const Type>(&another, 1)));
        }

        TEST_F(SchemaTest, RejectsTruncatedAndUnalignedHeaders) {
            auto bytes = std::as_writable_bytes(Span<Block>(&m_block, 1));
            EXPECT_EQ(load(bytes.first(12), m_registry, {}, m_root).get_code(), StatusCode::CorruptData);
            EXPECT_EQ(load(bytes.subspan(1), m_registry, {}, m_root).get_code(), StatusCode::CorruptData);
        }

        TEST_F(SchemaTest, EmptyRangesAndNullHandlesNeedNoBindings) {
            struct EmptyBlock {
                BlockHeader          header;
                sample::SettingsDesc value;
            };

            EmptyBlock data{m_block.header, {}};
            data.header.asset_count = 0;
            data.header.size        = sizeof(data);
            ASSERT_TRUE(load(std::as_writable_bytes(Span<EmptyBlock>(&data, 1)), m_registry, {}, m_root));
            EXPECT_EQ(m_root, &data.value);
            EXPECT_TRUE(data.value.slots.view().empty());
            EXPECT_TRUE(data.value.owner.handle().is_null());
        }

        TEST_F(SchemaTest, AssetNamesAndReferenceTargetsStayDistinct) {
            static_assert(std::is_same_v<sample::TextureSource, sample::TextureDesc>);
            static_assert(std::is_same_v<decltype(sample::Slot::texture), AssetRef<sample::Texture>>);
            static_assert(std::is_same_v<decltype(sample::SlotSource::texture), AssetRefSource<sample::Texture>>);
            static_assert(!std::is_assignable_v<AssetRefSource<sample::Texture>&, AssetRefSource<sample::Settings>>);
            EXPECT_EQ(&type_of<sample::TextureDesc>(), m_registry.find(TEXTURE_ID));
            EXPECT_EQ(&type_of<sample::SettingsDesc>(), m_registry.find(SETTINGS_ID));
            EXPECT_EQ(m_registry.find(StringId::from_string("sample.TextureDesc")), nullptr);
            const Uuid         id{{42}};
            sample::SlotSource source;
            source.texture = AssetRefSource<sample::Texture>(id);
            EXPECT_EQ(source.texture.uuid(), id);
        }

        TEST_F(SchemaTest, RelocatesAndFixesNestedReferences) {
            Block copy = m_block;
            ASSERT_TRUE(bind(copy));
            ASSERT_EQ(m_root, &copy.root);
            const auto& value = *static_cast<const sample::SettingsDesc*>(m_root);
            EXPECT_EQ(value.mode, sample::Mode::High);
            EXPECT_EQ(value.scale, 0.5f);
            EXPECT_EQ(value.owner.handle().hash(), m_entities[0]);
            ASSERT_EQ(value.slots.count, 1u);
            for (const auto& slot : value.slots) {
                const Handle<sample::Texture> handle = slot.texture.handle();
                EXPECT_EQ(handle.hash(), m_assets[0]);
                auto label = slot.label.view();
                EXPECT_EQ(StringView(label.data(), label.size()), "test");
            }
        }

        TEST_F(SchemaTest, BadEntityLeavesEarlierAssetUnchanged) {
            m_entities[0] = 0;
            std::byte original[sizeof(Block)];
            std::memcpy(original, &m_block, sizeof(Block));
            EXPECT_EQ(bind(m_block).get_code(), StatusCode::CorruptData);
            EXPECT_EQ(m_root, nullptr);
            EXPECT_EQ(std::memcmp(&m_block, original, sizeof(Block)), 0);
        }

        TEST_F(SchemaTest, RejectsInvalidBlocks) {
            auto corrupt = [&](auto change) {
                Block data = m_block;
                change(data);
                EXPECT_EQ(bind(data).get_code(), StatusCode::CorruptData);
                EXPECT_EQ(m_root, nullptr);
            };

            corrupt([](Block& b) { ++b.header.size; });
            corrupt([](Block& b) { b.header.alignment = 0; });
            corrupt([](Block& b) { b.header.asset_count = std::numeric_limits<u32>::max(); });
            corrupt([](Block& b) { b.root.slots.count = std::numeric_limits<u32>::max(); });
            corrupt([](Block& b) { ++b.root.slots.offset; });
            corrupt([](Block& b) { b.slot.label.offset = 0; });
            corrupt([](Block& b) { b.slot.label.count = std::numeric_limits<u32>::max(); });
            corrupt([](Block& b) { b.asset.type = SETTINGS_ID; });
            corrupt([](Block& b) { b.root.enabled.present = 2; });
            corrupt([](Block& b) { std::memset(&b.slot.texture, 255, 8); });
            ++m_block.header.layout;
            EXPECT_EQ(bind(m_block).get_code(), StatusCode::VersionMismatch);
            m_block.header.type = {};
            EXPECT_EQ(bind(m_block).get_code(), StatusCode::VersionMismatch);
        }

        TEST(SchemaDescriptions, OnDemandReferenceRemainsInCookedData) {
            for (const auto& type : schema_tools::generated::schema_tools::types::descriptions) {
                if (type.name != "sample.Slot") {
                    continue;
                }

                ASSERT_EQ(type.members.size(), 2u);
                EXPECT_FALSE(type.members.front().on_demand);
                const auto& field = type.members.back();
                EXPECT_TRUE(field.on_demand);
                EXPECT_FALSE(field.editor_only);
                EXPECT_EQ(type_of<sample::Slot>().fields.back().target, TEXTURE_ID);
                return;
            }

            FAIL();
        }

        TEST(SchemaDescriptions, EditableOrderAndArrayOperations) {
            sample::SettingsSource settings_source;
            for (const auto& type : schema_tools::generated::schema_tools::sample::descriptions) {
                if (type.name != "sample.Settings") {
                    continue;
                }

                EXPECT_EQ(type.members.front().name, "mode");
                EXPECT_EQ(type.members.back().name, "notes");
                EXPECT_TRUE(type.contains_asset_refs);
                EXPECT_FALSE(type.members.front().contains_asset_refs);
                EXPECT_TRUE(type.members[2].contains_asset_refs);
                EXPECT_FALSE(type.members[2].editor_only);
                EXPECT_TRUE(type.members[7].contains_asset_refs);
                EXPECT_TRUE(type.members[7].editor_only);
                EXPECT_EQ(type.members[7].type->name, "optional<array<ref<sample.Texture>, 2>>");
                auto ops = type.members[2].type->array;
                ASSERT_NE(ops, nullptr);
                ops->resize(&settings_source.slots, 2);
                EXPECT_EQ(ops->size(&settings_source.slots), 2u);
                auto bits = type.members[6].type->array;
                ASSERT_NE(bits, nullptr);
                bits->resize(&settings_source.bits, 2);
                bits->set_bit(&settings_source.bits, 1, true);
                EXPECT_TRUE(bits->get_bit(&settings_source.bits, 1));
                EXPECT_EQ(ops->element(&settings_source.slots, 1), &settings_source.slots[1]);
                return;
            }

            FAIL();
        }

        TEST_F(SchemaCompiler, PreservesSubdirectoriesAndRegeneratesOnlyChangedFiles) {
            namespace fs       = std::filesystem;
            const auto schemas = m_directory / "schemas";
            const auto output  = m_directory / "generated";
            fs::create_directories(schemas / "common");
            fs::create_directories(schemas / "scene");
            const auto dependency = schemas / "common/types.wgschema";
            const auto input      = schemas / "scene/types.wgschema";
            std::ofstream(dependency) << "namespace data; struct Item { id: u32; }";
            std::ofstream(
                input
            ) << R"(namespace scene; import "../common/types.wgschema"; struct Entry { item: data.Item; })";
            schema_tools::Options options{"fixture", output, {input}};
            ASSERT_EQ(schema_tools::compile(options), "");
            const auto headers = output / "include/wmoge/fixture";
            const auto src     = output / "src";
            auto       read    = [](const fs::path& path) {
                std::ifstream in(path);
                return std::string(std::istreambuf_iterator<char>(in), {});
            };

            const auto registration = src / "registration.generated.cpp";
            const auto before       = read(registration);
            EXPECT_NE(before.find("register_fixture("), std::string::npos);
            EXPECT_NE(
                read(headers / "scene/types.generated.hpp").find("<wmoge/fixture/common/types.generated.hpp>"),
                std::string::npos
            );
            EXPECT_NE(
                read(headers / "scene/types_source.generated.hpp")
                    .find("<wmoge/fixture/common/types_source.generated.hpp>"),
                std::string::npos
            );
            EXPECT_EQ(read(src / "scene/types.generated.cpp").find("register_fixture("), std::string::npos);
            const auto untouched = src / "common/types.generated.cpp";
            ASSERT_TRUE(fs::exists(untouched));
            const auto time     = fs::last_write_time(untouched);
            const auto original = read(src / "scene/types.generated.cpp");
            options.inputs      = {dependency, input};
            options.check       = true;
            EXPECT_EQ(schema_tools::compile(options), "");
            std::ofstream(
                input
            ) << R"(namespace scene; import "../common/types.wgschema"; struct Entry { item: data.Item; count: u32; })";
            EXPECT_FALSE(schema_tools::compile(options).empty());
            EXPECT_EQ(read(src / "scene/types.generated.cpp"), original);
            options.check = false;
            EXPECT_EQ(schema_tools::compile(options), "");
            EXPECT_NE(read(src / "scene/types.generated.cpp"), original);
            EXPECT_EQ(fs::last_write_time(untouched), time);
            EXPECT_EQ(read(registration), before);
            options.check = true;
            std::ofstream(src / "common/shader.generated.cpp") << "// Another generator\n";
            EXPECT_EQ(schema_tools::compile(options), "");
            fs::copy_file(untouched, src / "common/old.generated.cpp");
            EXPECT_NE(schema_tools::compile(options).find("unexpected generated file"), std::string::npos);
            std::ofstream(
                dependency
            ) << R"(namespace data; import "../scene/types.wgschema"; struct Item { id: u32; })";
            EXPECT_NE(schema_tools::compile(options).find("cyclic schema import"), std::string::npos);
        }

        TEST_F(SchemaCompiler, ImportsTypesOfOtherModules) {
            namespace fs      = std::filesystem;
            const auto engine = m_directory / "engine/schemas";
            const auto shared = m_directory / "shared/schemas";
            const auto game   = m_directory / "game/schemas";
            const auto output = m_directory / "game/generated";
            const auto input  = game / "spawner.wgschema";
            const auto write  = [](const fs::path& path, const std::string& text) {
                fs::create_directories(path.parent_path());
                std::ofstream(path) << text;
            };
            const auto read = [&](const fs::path& path) {
                std::ifstream in(output / path);
                return std::string(std::istreambuf_iterator<char>(in), {});
            };
            write(shared / "types.wgschema", "namespace shared; struct Range { from: u32; to: u32; }");
            write(engine / "scene/prefab.wgschema", "namespace engine; asset Prefab { count: u32; }");
            write(engine / "area.wgschema", R"(namespace engine;
                import <shared/types.wgschema>;
                struct Area { size: f32; range: shared.Range; })");
            schema_tools::Options options{"game", output, {input}};
            options.modules       = {{"engine", engine, true}, {"shared", shared, false}};
            options.export_macro  = "WG_GAME_API";
            options.export_header = "game/export.hpp";

            // A reference needs no header of the other module.
            write(input, R"(namespace game;
                import <engine/scene/prefab.wgschema>;
                component Spawner { prefab: ref<engine.Prefab>; })");
            ASSERT_EQ(schema_tools::compile(options), "");
            const fs::path header = "include/wmoge/game/spawner.generated.hpp";
            EXPECT_NE(read(header).find("namespace engine {\n\n    class Prefab;\n"), std::string::npos);
            EXPECT_EQ(read(header).find("<wmoge/engine/"), std::string::npos);
            EXPECT_NE(read(header).find("#include <game/export.hpp>"), std::string::npos);
            EXPECT_NE(read(header).find("WG_GAME_API Status register_game("), std::string::npos);

            // A value needs the header and brings its table, including nested ones of modules behind it.
            write(input, R"(namespace game;
                import <engine/scene/prefab.wgschema>;
                import <engine/area.wgschema>;
                component Spawner { prefab: ref<engine.Prefab>; areas: array<optional<engine.Area>, 2>; })");
            ASSERT_EQ(schema_tools::compile(options), "");
            EXPECT_NE(read(header).find("<wmoge/engine/area.generated.hpp>"), std::string::npos);
            EXPECT_EQ(read(header).find("<wmoge/engine/scene/"), std::string::npos);
            const auto table = read("src/spawner.generated.cpp");
            EXPECT_NE(table.find("constexpr Field fields_engine_Area[]"), std::string::npos);
            EXPECT_NE(table.find("constexpr Field fields_shared_Range[]"), std::string::npos);
            EXPECT_NE(table.find("static_assert(sizeof(::engine::Area) == 12);"), std::string::npos);
            EXPECT_EQ(read("registration.names").find("engine"), std::string::npos);
            EXPECT_EQ(read("src/registration.generated.cpp").find("engine"), std::string::npos);
            EXPECT_FALSE(fs::exists(output / "src/area.generated.cpp"));

            // A change in the other module makes the generated files outdated.
            options.check = true;
            ASSERT_EQ(schema_tools::compile(options), "");
            write(shared / "types.wgschema", "namespace shared; struct Range { from: u64; to: u32; }");
            EXPECT_NE(schema_tools::compile(options).find("stale"), std::string::npos);
        }

        TEST_F(SchemaCompiler, RejectsInvalidModuleImports) {
            namespace fs      = std::filesystem;
            const auto engine = m_directory / "engine/schemas";
            const auto shared = m_directory / "shared/schemas";
            const auto game   = m_directory / "game/schemas";
            fs::create_directories(engine);
            fs::create_directories(shared);
            fs::create_directories(game);
            std::ofstream(m_directory / "engine/outside.wgschema") << "namespace engine; struct Outside {}";
            std::ofstream(shared / "types.wgschema") << "namespace shared; struct Range { from: u32; }";
            std::ofstream(engine / "area.wgschema")
                << "namespace engine; import <shared/types.wgschema>; struct Area { range: shared.Range; }";
            std::ofstream(engine / "back.wgschema")
                << "namespace engine; import <game/input.wgschema>; struct Back { x: u8; }";
            const auto            input = game / "input.wgschema";
            schema_tools::Options options{"game", m_directory / "game/generated", {input}};
            options.modules = {{"engine", engine, true}, {"shared", shared, false}, {"game", game, false}};
            const std::pair<const char*, const char*> cases[] = {
                {"import <shared/types.wgschema>;", "game has no public dependency with schemas named shared"},
                {"import <other/types.wgschema>;", "game has no public dependency with schemas named other"},
                {"import <engine/missing.wgschema>;", "missing import engine/missing.wgschema"},
                {"import <engine/../outside.wgschema>;", "missing import engine/../outside.wgschema"},
                {"import <game/input.wgschema>;", "use quotes for a file of the same module"},
                {R"(import "../../engine/schemas/area.wgschema";)", "use <engine/...> for a file of another module"},
                {"import <engine>;", "expected <module/path.wgschema>"},
                {"import <engine/area.wgschema;", "expected <module/path.wgschema>"},
                {"import <engine/area.wgschema>; struct A { x: shared.Range; }", "input.wgschema:2:"},
            };
            for (const auto& [text, expected] : cases) {
                std::ofstream(input) << "namespace game;\n" << text << " struct B { y: u8; }";
                const auto error = schema_tools::compile(options);
                EXPECT_NE(error.find(expected), std::string::npos) << text << " " << error;
                EXPECT_NE(error.find("input.wgschema:2:"), std::string::npos) << text << " " << error;
            }

            std::ofstream(input) << "namespace game;\nimport <engine/back.wgschema>; struct B { y: u8; }";
            EXPECT_NE(schema_tools::compile(options).find("cyclic schema import"), std::string::npos);
        }

        TEST_F(SchemaCompiler, RegenerationAndLayoutChanges) {
            namespace fs                = std::filesystem;
            const auto            input = m_directory / "layout.wgschema";
            const auto            table = m_directory / "src/layout.generated.cpp";
            schema_tools::Options options{"fixture", m_directory, {input}};
            auto                  generate = [&](const char* fields) {
                std::ofstream(input) << "namespace fixture; struct Inner { " << fields
                                     << " } struct Outer { inner: Inner; }";
                EXPECT_TRUE(schema_tools::compile(options).empty());
                std::ifstream in(table);
                return std::string(std::istreambuf_iterator<char>(in), {});
            };

            auto initial = generate("x: u32 = 4;");
            ASSERT_FALSE(initial.empty());
            const auto time = fs::last_write_time(table);
            EXPECT_EQ(initial, generate("x: u32 = 5 [min(1)];"));
            EXPECT_EQ(time, fs::last_write_time(table));
            EXPECT_NE(initial, generate("x: i32;"));
            options.check = true;
            std::ofstream(input) << "namespace fixture; struct Empty {}";
            EXPECT_NE(schema_tools::compile(options).find("stale"), std::string::npos);
        }

        TEST_F(SchemaCompiler, RenamedTypeKeepsItsFieldsAndReportsActualRemovals) {
            namespace fs                      = std::filesystem;
            const auto                  input = m_directory / "item.wgschema";
            const schema_tools::Options options{"fixture", m_directory, {input}};
            std::ofstream(input) << "namespace data; struct Old { id: u64; value: i32; removed: bool; }";
            ASSERT_EQ(schema_tools::compile(options), "");
            std::ofstream(input) << R"(namespace data; struct Item [was("Old")] {
                id: u64 = 18446744073709551615 [max(18446744073709551615)];
                count: i32 [was("value")];
            })";
            std::ostringstream warnings;
            auto*              previous = std::cerr.rdbuf(warnings.rdbuf());
            const auto         error    = schema_tools::compile(options);
            std::cerr.rdbuf(previous);
            EXPECT_EQ(error, "");
            EXPECT_EQ(warnings.str(), "warning: removed data.Old.removed without was\n");
        }

        TEST_F(SchemaCompiler, WritesListDefaults) {
            const auto path = m_directory / "lists.wgschema";
            std::ofstream(path) << "namespace fixture;\n"
                                   "component A { a: Vec2 = [1, -2.5]; b: Vec4 = [0, 1e3, 2, 3]; "
                                   "c: Color = [1, 1, 0.5] [range(0, 1)]; d: Color = [0, 0, 0, 0]; }";
            ASSERT_EQ(schema_tools::compile({"fixture", m_directory, {path}, false}), "");
            std::ifstream     file(m_directory / "include/wmoge/fixture/lists.generated.hpp");
            const std::string text{std::istreambuf_iterator<char>(file), {}};
            for (const char* const line :
                 {"a = {1.0f, -2.5f};",
                  "b = {0.0f, 1e3f, 2.0f, 3.0f};",
                  "c = {1.0f, 1.0f, 0.5f};",
                  "d = {0.0f, 0.0f, 0.0f, 0.0f};"}) {
                EXPECT_NE(text.find(line), std::string::npos) << line << "\n" << text;
            }
        }

        TEST_F(SchemaCompiler, InvalidInputsHaveLocations) {
            const auto path = m_directory / "invalid.wgschema";
            for (auto invalid :
                 {"struct A { x: u32 = 09; }",
                  R"(import "missing.wgschema"; struct A {})",
                  "asset A {} struct ADesc {}",
                  "asset A {} struct ASource {}",
                  R"(struct A [settings("a")] { x: string; })",
                  R"(struct A [settings("a")] { x: string<2> = "abc"; })",
                  R"(struct A [settings("a")] { x: array<u8, 2>; })",
                  R"(struct A [settings("a")] {} struct B [settings("a")] {})",
                  R"(component A [settings("a")] { x: u8; })",
                  "struct A { x: string<32>; }",
                  "struct A { x: bool [user]; }",
                  "struct A { x: bool [live]; }",
                  R"(struct A { x: bool [unit("m")]; })",
                  R"(struct A [settings("a")] { x: u32 [live]; })",
                  R"(struct A [settings("a")] { x: f32 [min(0), live]; })",
                  R"(struct A [settings("a")] { x: string<4> [live]; })",
                  "struct A { x: bool [on_demand]; }",
                  "asset A { x: bool [save]; }",
                  "component A { x: entity [save]; }",
                  "struct A { x: optional<entity> [save]; }",
                  "struct A { x: entity; } struct B { x: array<A> [save]; }",
                  "struct A { x: bool [save, editor_only]; }",
                  R"(struct A [settings("a")] { x: bool [save]; })",
                  "asset A { x: ref<A> [on_demand, editor_only]; }",
                  "struct A { x: A; }",
                  "struct A { x: array<A>; }",
                  "struct A { x: array<array<u8>>; }",
                  "struct A { x: ref<A>; }",
                  "struct A { x: u8 = 256; }",
                  "struct A { x: u64 = 18446744073709551615 [max(18446744073709551614)]; }",
                  "struct A { x: i64 = -9223372036854775808 [min(-9223372036854775807)]; }",
                  "struct A { x: u8 [max(256)]; }",
                  "struct A { x: i32 [max(1.5)]; }",
                  "struct A { x: f32 = 1e-100; }",
                  R"(struct A { x: string = "abc" [max_length(2)]; })",
                  "struct A { x: f32 [multiline]; }",
                  "component A { x: string; }",
                  "struct A { x: i32 [unknown]; }",
                  "enum A : u8 { X, X }",
                  "struct A { x: u32 }",
                  "struct A { x: array<i8, 0>; }",
                  "struct A { x: i32 [range(3, 1)]; }",
                  "struct A { x: Vec3 = [1, 1]; }",
                  "struct A { x: Vec3 = [1, 1, 1, 1]; }",
                  "struct A { x: Color = [1, 1]; }",
                  "struct A { x: Vec3 = 1; }",
                  "struct A { x: Vec2 = [1, a]; }",
                  "struct A { x: Vec2 = [01, 1]; }",
                  "struct A { x: Vec2 = [1, 1; }",
                  "struct A { x: Vec2 = []; }",
                  "struct A { x: Vec2 = [1, 3] [range(0, 2)]; }",
                  "struct A { x: Color = [1, 1, 1] [max(0.5)]; }",
                  "struct A { x: Vec2 [range(2, 1)]; }",
                  "struct A { x: f32 = [1]; }",
                  "struct A { x: Quat = [0, 0, 0, 1]; }",
                  "struct A { x: Vec2i = [1, 1]; }",
                  "enum A : u8 { X = [1] }"}) {
                std::ofstream(path) << "namespace fixture;\n" << invalid;
                auto error = schema_tools::compile({"fixture", m_directory, {path}, true});
                EXPECT_NE(error.find("invalid.wgschema:2:"), std::string::npos) << invalid << " " << error;
            }
        }

    } // namespace

} // namespace wmoge::schema
