// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/reflection/attributes.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>
#include <wmoge/serialization_tools/document.hpp>
#include <wmoge/serialization_tools/node_id.hpp>
#include <wmoge/serialization_tools/validation.hpp>
#include <wmoge/serialization_tools_test/fixture_source.generated.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace wmoge::serialization_tools {

    using namespace reflection;

    namespace {

        const Uuid ASSET{{1, 2, 3}};
        const Uuid TEXTURE_A{{0xa0, 1}};
        const Uuid TEXTURE_B{{0xb0, 2}};
        const Uuid MESH{{0xc0, 3}};
        const Uuid ENTITY{{0xd0, 4}};

        template<typename T>
        [[nodiscard]] schema::AssetRefSource<T> ref(const Uuid& id) {
            return schema::AssetRefSource<T>(id);
        }

        /** @brief Object with a value other than the default in every field. */
        [[nodiscard]] fixture::DocumentSource make_document() {
            fixture::DocumentSource document;
            document.base                  = ref<fixture::Document>(ASSET);
            document.quality               = fixture::Quality::Low;
            document.usage                 = static_cast<fixture::Usage>(5);
            document.name                  = "123";
            document.title                 = "a: \"b\"\\\n\t\x01# \xc3\xa9";
            document.count                 = 10;
            document.big                   = std::numeric_limits<u64>::max() - 1;
            document.small                 = std::numeric_limits<i64>::max();
            document.ratio                 = 1.0 / 3.0;
            document.position              = {0.1f, -0.0f, 1e-30f};
            document.offset                = {1e300, 0.1};
            document.tint                  = {.r = 0.5f, .g = 0.25f, .b = 1.0f, .a = 0.0f};
            document.key_color             = {.r = 1, .g = 2, .b = 3, .a = 4};
            document.placement.translation = {1.0f, 2.0f, 3.0f};
            document.options               = {.label = "", .enabled = false};
            document.groups                = {
                {.title = "null", .slots = {{.name = "true", .texture = ref<fixture::Texture>(TEXTURE_A)}, {}}},
                {},
                {.title = "- x", .slots = {{.weight = 0.7f}}}
            };
            document.flags   = {true, false, true};
            document.usages  = {static_cast<fixture::Usage>(0), static_cast<fixture::Usage>(3)};
            document.names   = {"", "plain", "0x10"};
            document.texts   = {"[a]", "{b}", "~", " spaces ", "&x", "yes"};
            document.corners = {{1.0f, 2.0f, 3.0f}, {}};
            document.pair    = {ref<fixture::Texture>(TEXTURE_B), {}};
            document.maybe_slot.emplace();
            document.maybe_number  = {0, 1};
            document.maybe_numbers = {{}, {7, 1}};
            document.maybe_mesh.emplace(ref<fixture::Mesh>(MESH));
            document.owner    = ENTITY;
            document.neighbor = make_node_id(17);
            document.quest    = schema::ObjectId(ASSET);
            document.session  = TEXTURE_A;
            document.devices  = {MESH, {}};
            document.comment  = "line 1\nline 2\n";
            document.preview  = ref<fixture::Texture>(TEXTURE_B);
            return document;
        }

        template<typename T>
        [[nodiscard]] bool are_equal(T& a, T& b) {
            for (const MemberDescription& member : ObjectView(a).type().members) {
                if (!is_equal(ObjectView(a).field(member), ObjectView(b).field(member))) {
                    ADD_FAILURE() << member.name;
                    return false;
                }
            }

            return true;
        }

        /** @brief Read the fields below `data` of a file with a valid header. */
        template<typename T>
        [[nodiscard]] Diagnostics read(const std::string& data, T& out_object) {
            const Description& type = schema_tools::description_of<T>();
            std::string        text = "type: " + std::string(type.name) + "\nversion: 1\n";
            text += type.kind == "asset" ? "id: 01020300-0000-0000-0000-000000000000\n" : "# no ID\n";
            Diagnostics diagnostics;
            Document    document;
            EXPECT_TRUE(document.parse("test.yaml", text + "data:\n" + data, diagnostics)) << diagnostics.to_string();
            document.read(ObjectView(out_object), diagnostics);
            return diagnostics;
        }

        TEST(ReflectionTest, SplitsAttributes) {
            const auto attributes = parse_attributes(R"(category("A, (b\"") , hidden, range(-1, 2.5))");
            ASSERT_EQ(attributes.size(), 3u);
            EXPECT_EQ(unquote(attributes[0].args.at(0)), "A, (b\"");
            EXPECT_EQ(attributes[1].name, "hidden");
            EXPECT_TRUE(attributes[1].args.empty());
            EXPECT_EQ(attributes[2].name, "range");
            ASSERT_EQ(attributes[2].args.size(), 2u);
            EXPECT_EQ(attributes[2].args[0], "-1");
            EXPECT_EQ(attributes[2].args[1], "2.5");
            EXPECT_TRUE(parse_attributes({}).empty());
        }

        TEST(ReflectionTest, AccessesFieldsAndDefaults) {
            fixture::DocumentSource document;
            const ObjectView        view(document);
            const auto*             count = find_member(view.type(), "count");
            ASSERT_NE(count, nullptr);
            EXPECT_EQ(find_member(view.type(), "amount"), count);
            EXPECT_EQ(find_member(view.type(), "missing"), nullptr);
            EXPECT_EQ(static_cast<i64>(view.field(*count).get_integer()), -3);
            view.field(*count).set_integer(static_cast<u64>(-7));
            EXPECT_EQ(document.count, -7);

            const ValueView flags = view.field(*find_member(view.type(), "flags"));
            flags.resize(3);
            flags.element(1).set_bool(true);
            EXPECT_EQ(document.flags, (std::vector<bool>{false, true, false}));

            const OwnedObject defaults(view.type());
            EXPECT_FALSE(is_equal(view.field(*count), defaults.view().field(*count)));
            view.reset();
            EXPECT_TRUE(is_equal(view.field(*count), defaults.view().field(*count)));
            EXPECT_TRUE(document.flags.empty());

            fixture::Settings settings;
            const ValueView   title =
                ObjectView(settings).field(schema_tools::description_of<fixture::Settings>().members[0]);
            EXPECT_EQ(title.get_text(), "Demo");
            EXPECT_TRUE(title.set_text("123456789012"));
            EXPECT_FALSE(title.set_text("1234567890123"));
            EXPECT_EQ(settings.title.view(), "123456789012");
        }

        TEST(ReflectionTest, VisitsAssetReferences) {
            auto                     document = make_document();
            std::vector<std::string> paths;
            visit_asset_refs(ObjectView(document), [&](const AssetRefField& field) {
                paths.push_back(field.path());
                if (field.path() == "groups[0].slots[0].texture") {
                    EXPECT_TRUE(field.is_on_demand());
                    EXPECT_FALSE(field.is_editor_only());
                    EXPECT_EQ(field.asset_id(), TEXTURE_A);
                    EXPECT_EQ(field.asset_type(), StringId::from_string("fixture.Texture"));
                    EXPECT_FALSE(field.set(MESH, StringId::from_string("fixture.Mesh")));
                    EXPECT_TRUE(field.set(TEXTURE_B, field.asset_type()));
                }
            });
            EXPECT_EQ(
                paths,
                (std::vector<std::string>{"base", "groups[0].slots[0].texture", "pair[0]", "maybe_mesh", "preview"})
            );
            EXPECT_EQ(document.groups[0].slots[0].texture.uuid(), TEXTURE_B);

            const auto refs = collect_asset_refs(ObjectView(document));
            ASSERT_EQ(refs.size(), 3u);
            EXPECT_EQ(refs[1].id, TEXTURE_B);
            EXPECT_FALSE(refs[1].on_demand);
            EXPECT_FALSE(refs[1].editor_only);
        }

        TEST(DocumentTest, RoundTripsAsYamlAndJson) {
            for (const TextFormat format : {TextFormat::Yaml, TextFormat::Json}) {
                auto        source = make_document();
                std::string text;
                Diagnostics diagnostics;
                ASSERT_TRUE(write_document(ObjectView(source), ASSET, format, text, diagnostics))
                    << diagnostics.to_string();

                Document document;
                ASSERT_TRUE(document.parse("test", text, diagnostics)) << diagnostics.to_string() << text;
                EXPECT_EQ(document.type(), "fixture.Document");
                EXPECT_EQ(document.id(), ASSET);
                fixture::DocumentSource result;
                EXPECT_TRUE(document.read(ObjectView(result), diagnostics)) << diagnostics.to_string() << text;
                EXPECT_TRUE(are_equal(source, result)) << text;

                std::string again;
                ASSERT_TRUE(write_document(ObjectView(result), ASSET, format, again, diagnostics));
                EXPECT_EQ(again, text);
            }
        }

        TEST(DocumentTest, WritesOnlyChangedFieldsInSchemaOrder) {
            fixture::DocumentSource source;
            std::string             text;
            Diagnostics             diagnostics;
            ASSERT_TRUE(write_document(ObjectView(source), ASSET, TextFormat::Yaml, text, diagnostics));
            EXPECT_EQ(text, "type: fixture.Document\nid: 01020300-0000-0000-0000-000000000000\nversion: 1\ndata: {}\n");

            source.position        = {1.0f, 0.5f, 0.0f};
            source.usage           = static_cast<fixture::Usage>(3);
            source.options.enabled = false;
            source.groups          = {{.title = "a", .slots = {{.weight = 0.5f}, {}}}};
            ASSERT_TRUE(write_document(ObjectView(source), ASSET, TextFormat::Yaml, text, diagnostics));
            EXPECT_EQ(text.substr(text.find("data:")), R"(data:
  usage:
    - Read
    - Write
  position: [1, 0.5, 0]
  options:
    enabled: false
  groups:
    - title: a
      slots:
        - weight: 0.5
        - {}
)");
            ASSERT_TRUE(write_document(ObjectView(source), ASSET, TextFormat::Json, text, diagnostics));
            EXPECT_NE(text.find("\"position\": [1, 0.5, 0]"), std::string::npos) << text;
        }

        TEST(DocumentTest, ReportsAllProblemsWithLineAndPath) {
            fixture::DocumentSource object;
            const Diagnostics       diagnostics = read(
                R"(  quality: Best
  usage: [Read, Fly]
  count: 11
  title: a title that is too long
  groups:
    - title: ok
      slots:
        - weight: 2
        - weight: heavy
          size: 3
  position: [1, 2]
  owner: nobody
  old: 1
  big: -1
  pair: [a, b, c]
  placement: { translation: [1, 2, 3], shear: 1 }
  flags: [yes]
  amount: 1
)",
                object
            );
            EXPECT_EQ(diagnostics.to_string(), R"(test.yaml:5: error: quality: 'Best' is not a valid fixture.Quality
test.yaml:6: error: usage: 'Fly' is not a valid fixture.Usage
test.yaml:13: error: groups[0].slots[1].weight: 'heavy' is not a valid f32
test.yaml:14: error: groups[0].slots[1].size: unknown field of fixture.Slot
test.yaml:15: error: position: expected a list of 3 numbers
test.yaml:16: error: owner: 'nobody' is not a valid entity
test.yaml:17: error: old: unknown field of fixture.Document
test.yaml:18: error: big: '-1' is not a valid u64
test.yaml:19: error: pair: expected at most 2 elements
test.yaml:20: error: placement.shear: unknown field of Transform
test.yaml:21: error: flags[0]: 'yes' is not a valid bool
test.yaml:22: error: count: the field is set twice by its current and previous name
test.yaml:8: error: title: length 24 exceeds 16
test.yaml:12: error: groups[0].slots[0].weight: 2 is greater than 1
)");
            EXPECT_EQ(object.quality, fixture::Quality::High);
            EXPECT_EQ(object.title, "Untitled");
            EXPECT_EQ(object.groups.at(0).title, "ok");
            EXPECT_EQ(object.groups.at(0).slots.at(0).weight, 1.0f);
            EXPECT_EQ(object.placement.translation, Vec3(1.0f, 2.0f, 3.0f));
        }

        TEST(DocumentTest, KeepsDefaultsOfMissingFieldsAndFindsRenamedOnes) {
            fixture::DocumentSource object;
            object.title = "changed";
            EXPECT_TRUE(read("  amount: 4\n  groups: [{ slots: [{}] }]\n", object).empty());
            EXPECT_EQ(object.title, "Untitled");
            EXPECT_EQ(object.count, 4);
            EXPECT_EQ(object.quality, fixture::Quality::High);
            EXPECT_EQ(object.groups.at(0).slots.at(0).name, "slot");
            EXPECT_EQ(object.groups.at(0).slots.at(0).weight, 1.0f);

            Diagnostics diagnostics;
            Document    document;
            EXPECT_TRUE(document.parse(
                "test",
                "type: fixture.Paper\nid: 01020300-0000-0000-0000-000000000000\nversion: 1\n",
                diagnostics
            ));
            EXPECT_TRUE(document.read(ObjectView(object), diagnostics)) << diagnostics.to_string();
        }

        TEST(DocumentTest, ReadsAndWritesPartsOfAFile) {
            fixture::DocumentSource source;
            source.count    = 5;
            source.title    = "yes";
            source.neighbor = make_node_id(40);
            source.names    = {"a", "b"};
            Diagnostics diagnostics;
            yaml::Node  node;
            ASSERT_TRUE(write_fields(ObjectView(source), node, diagnostics));
            ASSERT_NE(node.find("neighbor"), nullptr);
            EXPECT_EQ(node.find("neighbor")->value, "40");
            EXPECT_EQ(node.find("big"), nullptr);

            // Merging changes only the given fields and replaces arrays.
            fixture::DocumentSource target;
            target.big   = 7;
            target.names = {"c", "d", "e"};
            ASSERT_TRUE(read_fields(node, "nodes[3]", ObjectView(target), ReadMode::Merge, diagnostics));
            EXPECT_EQ(target.big, 7u);
            EXPECT_EQ(target.title, "yes");
            EXPECT_EQ(target.names, source.names);
            node.children.front().key = "other";
            EXPECT_FALSE(read_fields(node, "nodes[3]", ObjectView(target), ReadMode::Merge, diagnostics));
            EXPECT_NE(diagnostics.to_string().find("nodes[3].other: unknown field"), std::string::npos);

            // Written nodes keep the difference between text and other values.
            for (const TextFormat format : {TextFormat::Yaml, TextFormat::Json}) {
                Diagnostics ignored;
                std::string text;
                ASSERT_TRUE(write_fields(ObjectView(source), node, ignored));
                ASSERT_TRUE(
                    write_document({.type = "fixture.Document", .id = ASSET, .data_node = &node}, format, text, ignored)
                );
                Document document;
                ASSERT_TRUE(document.parse("test", text, ignored)) << text;
                fixture::DocumentSource result;
                ASSERT_TRUE(document.read(ObjectView(result), ignored)) << ignored.to_string() << text;
                EXPECT_TRUE(are_equal(source, result)) << text;
            }
        }

        TEST(DocumentTest, RequiredFieldsNeedValues) {
            fixture::StrictSource object;
            EXPECT_EQ(read("  label: ''\n", object).to_string(), R"(test.yaml:4: error: source: a value is required
test.yaml:5: error: label: a value is required
test.yaml:4: error: items: a value is required
test.yaml:4: error: mode: a value is required
)");
            EXPECT_TRUE(
                read("  {source: a0010000-0000-0000-0000-000000000000, label: x, items: [0], mode: Low}\n", object)
                    .empty()
            );
        }

        TEST(DocumentTest, RejectsInvalidFiles) {
            const auto parse = [](const std::string& text) {
                Diagnostics             diagnostics;
                Document                document;
                fixture::DocumentSource object;
                if (document.parse("test", text, diagnostics)) {
                    document.read(ObjectView(object), diagnostics);
                }

                return diagnostics.to_string();
            };
            const std::string id = "id: 01020300-0000-0000-0000-000000000000\n";
            EXPECT_NE(parse("a: [1, 2"), "");
            EXPECT_NE(parse(""), "");
            EXPECT_NE(parse("[1, 2]"), "");
            EXPECT_NE(parse("a: 1\na: 2\n").find("duplicate key"), std::string::npos);
            EXPECT_EQ(parse("a: 1\nb: *bold\n"), "test:2: error: unknown alias 'bold'\n");
            EXPECT_EQ(parse("a: 1\n*bold : 2\n"), "test:2: error: unknown alias 'bold'\n");
            EXPECT_EQ(parse("a: *late\nb: &late 1\n"), "test:1: error: unknown alias 'late'\n");
            EXPECT_EQ(parse("a: &loop\n  - 1\n  - *loop\n"), "test:3: error: alias 'loop' contains itself\n");
            EXPECT_NE(parse(id + "version: 1\n").find("type: a value is required"), std::string::npos);
            EXPECT_NE(parse(id + "type: fixture.Document\n").find("version: a value"), std::string::npos);
            EXPECT_NE(parse(id + "type: fixture.Document\nversion: 2\n").find("version '2'"), std::string::npos);
            EXPECT_NE(parse(id + "type: fixture.Mesh\nversion: 1\n").find("expected fixture.Doc"), std::string::npos);
            EXPECT_NE(parse("type: fixture.Document\nversion: 1\n").find("needs an ID"), std::string::npos);
            EXPECT_NE(parse("type: fixture.Document\nversion: 1\nid: 5\n").find("valid UUID"), std::string::npos);
            EXPECT_NE(parse(id + "type: fixture.Document\nversion: 1\nx: 1\n").find("unknown sec"), std::string::npos);
            EXPECT_EQ(parse(id + "type: fixture.Document\nversion: 1\nimport: { importer: a, source: b }\n"), "");
            EXPECT_EQ(
                parse(id + "type: fixture.Document\nversion: 1\nimport: { source: [], other: 1 }\n"),
                "test:4: error: import.source: expected a text\n"
                "test:4: error: import.other: unknown field\n"
                "test:4: error: import.importer: a value is required\n"
                "test:4: error: import.source: a value is required\n"
            );
        }

        TEST(DocumentTest, ReadsCompactJson) {
            fixture::Settings settings;
            Diagnostics       diagnostics;
            Document          document;
            ASSERT_TRUE(document.parse(
                "test",
                "{\"type\":\"fixture.Settings\",\"version\":1,\"data\":{\"title\":\"a\\u00e9/\",\"level\":\"Low\"}}",
                diagnostics
            )) << diagnostics.to_string();
            EXPECT_TRUE(document.read(ObjectView(settings), diagnostics)) << diagnostics.to_string();
            EXPECT_EQ(settings.title.view(), "a\xc3\xa9/");
            EXPECT_EQ(settings.level, fixture::Quality::Low);
        }

        TEST(DocumentTest, RejectsValuesWithoutTextForm) {
            fixture::DocumentSource object;
            object.ratio     = std::numeric_limits<f64>::quiet_NaN();
            object.quality   = static_cast<fixture::Quality>(3);
            object.title     = "\xff";
            std::string text = "old";
            Diagnostics diagnostics;
            EXPECT_FALSE(write_document(ObjectView(object), ASSET, TextFormat::Yaml, text, diagnostics));
            EXPECT_EQ(diagnostics.items.size(), 3u);
            EXPECT_TRUE(text.empty());
            Diagnostics invalid;
            EXPECT_FALSE(validate(ObjectView(object), invalid));
            EXPECT_EQ(invalid.items.size(), 3u) << invalid.to_string();
        }

        /** @brief Store a block in a cooked file and return the memory that holds it. */
        [[nodiscard]] std::vector<byte> make_file(Span<const byte> block, Span<byte>& out_file) {
            const usize       size = serialization::get_cooked_file_size(block);
            std::vector<byte> memory(size + serialization::COOKED_FILE_ALIGNMENT);
            const usize       start = serialization::COOKED_FILE_ALIGNMENT
                                      - reinterpret_cast<uptr>(memory.data()) % serialization::COOKED_FILE_ALIGNMENT;
            out_file                = Span<byte>(memory).subspan(start, size);
            EXPECT_TRUE(serialization::write_cooked_file(block, out_file));
            return memory;
        }

        TEST(CookingTest, YamlBecomesACookedFileThatIsReadInPlace) {
            auto              source = make_document();
            std::string       text;
            Diagnostics       diagnostics;
            const Uuid        entities[] = {MESH, ENTITY, make_node_id(17)};
            std::vector<byte> block;
            ASSERT_TRUE(write_document(ObjectView(source), ASSET, TextFormat::Yaml, text, diagnostics));
            Document document;
            ASSERT_TRUE(document.parse("test", text, diagnostics));
            fixture::DocumentSource object;
            ASSERT_TRUE(document.read(ObjectView(object), diagnostics));
            ASSERT_TRUE(cook_object(ObjectView(object), entities, block, diagnostics)) << diagnostics.to_string();

            // The original object differs in unused capacity and freed memory, which must not reach the block.
            std::vector<byte> same;
            ASSERT_TRUE(cook_object(ObjectView(source), entities, same, diagnostics));
            EXPECT_EQ(block, same);

            Span<byte>              file;
            const std::vector<byte> memory = make_file(block, file);
            const auto              opened = serialization::open_cooked_file(file);
            ASSERT_TRUE(opened);

            schema::BlockHeader header;
            std::memcpy(&header, opened.value().data(), sizeof(header));
            ASSERT_EQ(header.asset_count, 4u);
            const u64  assets[]         = {0x100000001, 0x100000002, 0x100000003, 0x100000004};
            const u64  entity_handles[] = {0x200000001, 0x200000002, 0x200000003};
            const auto root = schema::open_block<fixture::DocumentDesc>(opened.value(), {assets, entity_handles});
            ASSERT_TRUE(root) << static_cast<int>(root.status().get_code());

            const fixture::DocumentDesc& desc = *root.value();
            EXPECT_EQ(desc.base.handle().hash(), assets[0]);
            EXPECT_EQ(desc.quality, fixture::Quality::Low);
            EXPECT_EQ(static_cast<u16>(desc.usage), 5);
            EXPECT_EQ(desc.name, StringId::from_string("123"));
            EXPECT_EQ(StringView(desc.title.view().data(), desc.title.count), source.title);
            EXPECT_EQ(desc.big, source.big);
            EXPECT_EQ(desc.small, source.small);
            EXPECT_EQ(desc.placement.translation, source.placement.translation);
            EXPECT_FALSE(desc.options.enabled);
            ASSERT_EQ(desc.groups.count, 3u);
            const fixture::Group& group = *desc.groups.begin();
            ASSERT_EQ(group.slots.count, 2u);
            EXPECT_EQ(group.slots.view()[0].texture.handle().hash(), assets[1]);
            EXPECT_EQ(group.slots.view()[1].name, StringId::from_string("slot"));
            EXPECT_EQ(group.slots.view()[1].weight, 1.0f);
            ASSERT_EQ(desc.flags.count, 3u);
            EXPECT_TRUE(desc.flags.view()[2]);
            EXPECT_EQ(StringView(desc.texts.view()[3].view().data(), desc.texts.view()[3].count), " spaces ");
            EXPECT_EQ(desc.pair[0].handle().hash(), assets[2]);
            EXPECT_TRUE(desc.pair[1].handle().is_null());
            EXPECT_EQ(desc.maybe_slot.present, 1);
            EXPECT_EQ(desc.maybe_numbers.view()[0].present, 0);
            EXPECT_EQ(desc.maybe_numbers.view()[1].value, 7);
            EXPECT_EQ(desc.maybe_mesh.value.handle().hash(), assets[3]);
            EXPECT_EQ(desc.owner.handle().hash(), entity_handles[1]);
            EXPECT_EQ(desc.neighbor.handle().hash(), entity_handles[2]);
            EXPECT_EQ(desc.quest.uuid(), ASSET);
            EXPECT_EQ(desc.session, TEXTURE_A);
            ASSERT_EQ(desc.devices.count, 2u);
            EXPECT_EQ(desc.devices.view()[0], MESH);
            EXPECT_TRUE(desc.devices.view()[1].is_null());
        }

        TEST(CookingTest, IgnoresEditorOnlyFieldsAndUnusedBytes) {
            fixture::DocumentSource object;
            Diagnostics             diagnostics;
            std::vector<byte>       plain;
            ASSERT_TRUE(cook_object(ObjectView(object), {}, plain, diagnostics));
            object.comment      = "text";
            object.preview      = ref<fixture::Texture>(TEXTURE_A);
            object.maybe_number = {5, 0};
            std::vector<byte> edited;
            ASSERT_TRUE(cook_object(ObjectView(object), {}, edited, diagnostics));
            EXPECT_EQ(plain, edited);

            fixture::Settings settings;
            settings.title.assign("long title");
            settings.title.assign("x");
            fixture::Settings fresh;
            fresh.title.assign("x");
            ASSERT_TRUE(cook_object(ObjectView(settings), {}, plain, diagnostics));
            ASSERT_TRUE(cook_object(ObjectView(fresh), {}, edited, diagnostics));
            EXPECT_EQ(plain, edited);
            EXPECT_TRUE(schema::open_block<fixture::Settings>(plain));
        }

        TEST(CookingTest, ListDefaultsFillLeftOutFields) {
            fixture::DocumentSource object;
            EXPECT_TRUE(read("  options: { enabled: false }\n", object).items.empty());
            EXPECT_EQ(object.options.scale, Vec3(1.0f, 0.5f, -2.0f));
            EXPECT_EQ(object.options.shade, (Color{1.0f, 0.25f, 0.0f, 1.0f}));

            // The limits apply to each number.
            object.options.scale.y = 11.0f;
            std::vector<byte> block;
            Diagnostics       diagnostics;
            EXPECT_FALSE(cook_object(ObjectView(object), {}, block, diagnostics));
            EXPECT_EQ(diagnostics.to_string(), "object: error: options.scale: 11 is greater than 10\n");
        }

        TEST(CookingTest, FailsForProblemsOfFileAndObject) {
            fixture::DocumentSource object;
            Diagnostics             unknown = read("  old: 1\n", object);
            std::vector<byte>       block(1);
            EXPECT_EQ(unknown.items.size(), 1u);
            EXPECT_FALSE(cook_object(ObjectView(object), {}, block, unknown));
            EXPECT_TRUE(block.empty());

            object.count = 100;
            Diagnostics range;
            EXPECT_FALSE(cook_object(ObjectView(object), {}, block, range));
            EXPECT_EQ(range.to_string(), "object: error: count: 100 is greater than 10\n");

            object.count = 0;
            object.owner = ENTITY;
            Diagnostics entity;
            EXPECT_FALSE(cook_object(ObjectView(object), {}, block, entity));
            EXPECT_EQ(entity.to_string(), "object: error: owner: the entity is not part of the scene\n");

            fixture::ClashSource clash;
            clash.texture = ref<fixture::Texture>(MESH);
            clash.mesh    = ref<fixture::Mesh>(MESH);
            Diagnostics types;
            EXPECT_FALSE(cook_object(ObjectView(clash), {}, block, types));
            EXPECT_EQ(types.items.at(0).path, "mesh");
        }

    } // namespace

} // namespace wmoge::serialization_tools
