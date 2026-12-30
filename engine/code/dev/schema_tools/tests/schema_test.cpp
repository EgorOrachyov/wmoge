// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/schema_tools/compiler.hpp>
#include <wmoge/schema_tools/sample_source.generated.hpp>

#include <cstring>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <sstream>

namespace sample {
    // The generated header must leave this name available to the runtime asset owner.
    class Texture {
    public:
        TextureDesc description;
        wmoge::u64  resource{};
    };
} // namespace sample

namespace wmoge::schema {
    namespace {
        constexpr auto settings = StringId::from_string("sample.Settings");
        constexpr auto texture  = StringId::from_string("sample.Texture");

        struct Block {
            BlockHeader          header;
            AssetRecord          asset;
            sample::SettingsDesc root;
            sample::Slot         slot;
            char                 text[4] = {'t', 'e', 's', 't'};
        };

        class SchemaTest : public testing::Test {
        protected:
            const Type*  storage[16]{};
            TypeRegistry registry{storage};
            Block        block{};
            const void*  root{};
            u64          assets[1]   = {0x100000008ULL};
            u64          entities[1] = {0x300000002ULL};

            void SetUp() override {
                ASSERT_TRUE(register_schema_tools(registry));
                ASSERT_NE(registry.find(settings), nullptr);
                block.header =
                    {settings, registry.find(settings)->layout, sizeof(Block), alignof(sample::SettingsDesc), 1, 0};
                block.asset      = {Uuid{{1}}, texture};
                block.root.slots = {
                    1,
                    offsetof(Block, slot) - offsetof(Block, root) - offsetof(sample::SettingsDesc, slots)
                };
                block.slot.label = {4, offsetof(Block, text) - offsetof(Block, slot)};
                const u64 index  = 1;
                std::memcpy(&block.slot.texture, &index, sizeof(index));
                std::memcpy(&block.root.owner, &index, sizeof(index));
            }

            Status bind(Block& data) {
                return load(std::as_writable_bytes(Span<Block>(&data, 1)), registry, {assets, entities}, root);
            }
        };

        TEST_F(SchemaTest, SettingsAreAvailableBeforeServices) {
            const auto& type = type_of<sample::RendererSettings>();
            EXPECT_EQ(registry.find(type.id), &type);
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
            const auto count = registry.types().size();
            EXPECT_FALSE(registry.add(Span<const Type>(&duplicate, 1)));
            EXPECT_EQ(registry.types().size(), count);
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
            auto bytes = std::as_writable_bytes(Span<Block>(&block, 1));
            auto wrong = open_block<sample::TextureDesc>(bytes);
            EXPECT_EQ(wrong.status().get_code(), StatusCode::VersionMismatch);
            auto result = open_block<sample::SettingsDesc>(bytes, {assets, entities});
            ASSERT_TRUE(result.status());
            EXPECT_EQ(result.value(), &block.root);
            EXPECT_EQ(result.value()->owner.handle().hash(), entities[0]);
        }

        TEST(SchemaRegistration, CapacityFailureRollsBackEarlierFiles) {
            const Type*  slots[3]{};
            TypeRegistry registry{slots};
            EXPECT_EQ(register_schema_tools(registry).get_code(), StatusCode::OutOfCapacity);
            EXPECT_TRUE(registry.types().empty());
            EXPECT_EQ(registry.find(settings), nullptr);
        }

        TEST_F(SchemaTest, RegistrationIsAtomicAndFreezes) {
            static_assert(!std::is_copy_constructible_v<TypeRegistry>);
            EXPECT_FALSE(register_schema_tools(registry));
            Type extra{StringId::from_string("extra"), 1, 4, 4, {}};
            Type batch[] = {extra, *registry.find(texture)};
            EXPECT_FALSE(registry.add(batch));
            EXPECT_EQ(registry.find(extra.id), nullptr);
            const Field invalid[] = {{Kind::Array, 0, 8, 4}};
            Type        broken{extra.id, 1, 8, 4, invalid};
            EXPECT_FALSE(registry.add(Span<const Type>(&broken, 1)));
            EXPECT_TRUE(registry.add(Span<const Type>(&extra, 1)));
            registry.freeze();
            Type another{StringId::from_string("another"), 1, 4, 4, {}};
            EXPECT_FALSE(registry.add(Span<const Type>(&another, 1)));
        }

        TEST_F(SchemaTest, RejectsTruncatedAndUnalignedHeaders) {
            auto bytes = std::as_writable_bytes(Span<Block>(&block, 1));
            EXPECT_EQ(load(bytes.first(12), registry, {}, root).get_code(), StatusCode::CorruptData);
            EXPECT_EQ(load(bytes.subspan(1), registry, {}, root).get_code(), StatusCode::CorruptData);
        }

        TEST_F(SchemaTest, EmptyRangesAndNullHandlesNeedNoBindings) {
            struct EmptyBlock {
                BlockHeader          header;
                sample::SettingsDesc value;
            };
            EmptyBlock data{block.header, {}};
            data.header.asset_count = 0;
            data.header.size        = sizeof(data);
            ASSERT_TRUE(load(std::as_writable_bytes(Span<EmptyBlock>(&data, 1)), registry, {}, root));
            EXPECT_EQ(root, &data.value);
            EXPECT_TRUE(data.value.slots.view().empty());
            EXPECT_TRUE(data.value.owner.handle().is_null());
        }

        TEST_F(SchemaTest, AssetNamesAndReferenceTargetsStayDistinct) {
            static_assert(std::is_same_v<sample::TextureSource, sample::TextureDesc>);
            static_assert(std::is_same_v<decltype(sample::Slot::texture), AssetRef<sample::Texture>>);
            static_assert(std::is_same_v<decltype(sample::SlotSource::texture), AssetRefSource<sample::Texture>>);
            static_assert(!std::is_assignable_v<AssetRefSource<sample::Texture>&, AssetRefSource<sample::Settings>>);
            EXPECT_EQ(&type_of<sample::TextureDesc>(), registry.find(texture));
            EXPECT_EQ(&type_of<sample::SettingsDesc>(), registry.find(settings));
            EXPECT_EQ(registry.find(StringId::from_string("sample.TextureDesc")), nullptr);
            const Uuid         id{{42}};
            sample::SlotSource source;
            source.texture = AssetRefSource<sample::Texture>(id);
            EXPECT_EQ(source.texture.uuid(), id);
        }

        TEST_F(SchemaTest, RelocatesAndFixesNestedReferences) {
            Block copy = block;
            ASSERT_TRUE(bind(copy));
            ASSERT_EQ(root, &copy.root);
            const auto& value = *static_cast<const sample::SettingsDesc*>(root);
            EXPECT_EQ(value.mode, sample::Mode::High);
            EXPECT_EQ(value.scale, 0.5f);
            EXPECT_EQ(value.owner.handle().hash(), entities[0]);
            ASSERT_EQ(value.slots.count, 1u);
            for (const auto& slot : value.slots) {
                const Handle<sample::Texture> handle = slot.texture.handle();
                EXPECT_EQ(handle.hash(), assets[0]);
                auto label = slot.label.view();
                EXPECT_EQ(StringView(label.data(), label.size()), "test");
            }
        }

        TEST_F(SchemaTest, BadEntityLeavesEarlierAssetUnchanged) {
            entities[0]         = 0;
            const auto original = block;
            EXPECT_EQ(bind(block).get_code(), StatusCode::CorruptData);
            EXPECT_EQ(root, nullptr);
            EXPECT_EQ(std::memcmp(&block, &original, sizeof(block)), 0);
        }

        TEST_F(SchemaTest, RejectsInvalidBlocks) {
            auto corrupt = [&](auto change) {
                Block data = block;
                change(data);
                EXPECT_EQ(bind(data).get_code(), StatusCode::CorruptData);
                EXPECT_EQ(root, nullptr);
            };
            corrupt([](Block& b) { ++b.header.size; });
            corrupt([](Block& b) { b.header.alignment = 0; });
            corrupt([](Block& b) { b.header.asset_count = UINT32_MAX; });
            corrupt([](Block& b) { b.root.slots.count = UINT32_MAX; });
            corrupt([](Block& b) { ++b.root.slots.offset; });
            corrupt([](Block& b) { b.slot.label.offset = 0; });
            corrupt([](Block& b) { b.slot.label.count = UINT32_MAX; });
            corrupt([](Block& b) { b.asset.type = settings; });
            corrupt([](Block& b) { b.root.enabled.present = 2; });
            corrupt([](Block& b) { std::memset(&b.slot.texture, 255, 8); });
            ++block.header.layout;
            EXPECT_EQ(bind(block).get_code(), StatusCode::VersionMismatch);
            block.header.type = {};
            EXPECT_EQ(bind(block).get_code(), StatusCode::VersionMismatch);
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
                EXPECT_EQ(type_of<sample::Slot>().fields.back().target, texture);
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
                EXPECT_EQ(type.members[7].type, "optional<array<ref<sample.Texture>, 2>>");
                auto ops = type.members[2].array;
                ASSERT_NE(ops, nullptr);
                ops->resize(&settings_source.slots, 2);
                EXPECT_EQ(ops->size(&settings_source.slots), 2u);
                auto bits = type.members[6].array;
                ASSERT_NE(bits, nullptr);
                bits->resize(&settings_source.bits, 2);
                bits->set_bit(&settings_source.bits, 1, true);
                EXPECT_TRUE(bits->get_bit(&settings_source.bits, 1));
                EXPECT_EQ(ops->element(&settings_source.slots, 1), &settings_source.slots[1]);
                return;
            }
            FAIL();
        }

        TEST(SchemaCompiler, PreservesSubdirectoriesAndRegeneratesOnlyChangedFiles) {
            namespace fs             = std::filesystem;
            const fs::path directory = "schema_files_test";
            ASSERT_TRUE(fs::create_directory(directory));
            const auto schemas = directory / "schemas";
            const auto output  = directory / "generated";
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
            fs::remove_all(directory);
        }

        TEST(SchemaCompiler, RegenerationAndLayoutChanges) {
            namespace fs             = std::filesystem;
            const fs::path directory = "schema_regeneration_test";
            ASSERT_TRUE(fs::create_directory(directory));
            const auto            input = directory / "layout.wgschema";
            const auto            table = directory / "src/layout.generated.cpp";
            schema_tools::Options options{"fixture", directory, {input}};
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
            fs::remove_all(directory);
        }

        TEST(SchemaCompiler, RenamedTypeKeepsItsFieldsAndReportsActualRemovals) {
            namespace fs             = std::filesystem;
            const fs::path directory = "schema_rename_test";
            ASSERT_TRUE(fs::create_directory(directory));
            const auto                  input = directory / "item.wgschema";
            const schema_tools::Options options{"fixture", directory, {input}};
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
            fs::remove_all(directory);
        }

        TEST(SchemaCompiler, InvalidInputsHaveLocations) {
            const std::filesystem::path directory = "schema_invalid_test";
            ASSERT_TRUE(std::filesystem::create_directory(directory));
            const auto path = directory / "invalid.wgschema";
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
                  "struct A { x: bool [on_demand]; }",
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
                  "struct A { x: i32 [range(3, 1)]; }"}) {
                std::ofstream(path) << "namespace fixture;\n" << invalid;
                auto error = schema_tools::compile({"fixture", directory, {path}, true});
                EXPECT_NE(error.find("invalid.wgschema:2:"), std::string::npos) << invalid << " " << error;
            }
            std::filesystem::remove_all(directory);
        }
    } // namespace
} // namespace wmoge::schema
