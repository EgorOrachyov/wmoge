// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "cooking_test_utils.hpp"

namespace wmoge::asset_test {

    namespace {

        class ImportTest : public ContentTest {
        protected:
            [[nodiscard]] std::string import(asset_tools::ImportRequest request) {
                asset_tools::ContentIndex index;
                EXPECT_TRUE(scan(index));
                Diagnostics diagnostics;
                request.root = "project";
                static_cast<void>(asset_tools::import_source(
                    m_files,
                    m_asset_types,
                    m_importers,
                    index,
                    request,
                    m_import,
                    diagnostics
                ));
                return diagnostics.to_string();
            }

            asset_tools::ImportResult m_import;
        };

        TEST_F(ImportTest, KeepsAssetsWhenImportingAgain) {
            using Paths = std::vector<std::string>;
            write_text("sources/weapons.lines", "sword=5\naxe=7\n");
            ItemImport                   settings{.scale = 3};
            const reflection::ObjectView view(settings);
            EXPECT_EQ(import({.source = "sources/weapons.lines", .folder = "weapons", .settings = &view}), "");
            EXPECT_EQ(
                m_import.created,
                (Paths{"project:/assets/weapons/axe.wgitem", "project:/assets/weapons/sword.wgitem"})
            );
            const std::string sword = read_text("project:/assets/weapons/sword.wgitem");
            EXPECT_NE(sword.find("importer: test.lines"), std::string::npos) << sword;
            EXPECT_NE(sword.find("source: sources/weapons.lines"), std::string::npos) << sword;
            EXPECT_NE(sword.find("part: sword"), std::string::npos) << sword;
            EXPECT_NE(sword.find("scale: 3"), std::string::npos) << sword;
            EXPECT_EQ(sword.find("data:"), std::string::npos) << sword;

            // Moving a file does not change its identity.
            ASSERT_TRUE(m_files.rename("project:/assets/weapons/sword.wgitem", "project:/assets/moved.wgitem"));
            write_text("sources/weapons.lines", "sword=5\nbow=1\n");
            EXPECT_EQ(import({.source = "sources/weapons.lines", .folder = "weapons"}), "");
            EXPECT_EQ(m_import.created, Paths{"project:/assets/weapons/bow.wgitem"});
            EXPECT_EQ(m_import.kept, Paths{"project:/assets/moved.wgitem"});
            EXPECT_EQ(m_import.missing, Paths{"project:/assets/weapons/axe.wgitem"});
            EXPECT_EQ(read_text("project:/assets/moved.wgitem"), sword);

            asset_tools::ContentIndex index;
            ASSERT_TRUE(scan(index));
            EXPECT_EQ(index.get_entries().size(), 3u);
        }

        TEST_F(ImportTest, ReportsProblemsWithoutWritingFiles) {
            write_text("sources/a.lines", "sword=5\nfree=1\n");
            write_text("sources/bad.lines", "sword\n");
            write_text("sources/a.png", "");
            write_item(1, "{}");
            ASSERT_TRUE(m_files.rename("project:/assets/1.wgitem", "project:/assets/sword.wgitem"));
            const auto check = [&](const std::string& source, const std::string& message) {
                const std::string text = import({.source = source});
                EXPECT_NE(text.find(message), std::string::npos) << text;
            };
            check("sources/a.lines", "'project:/assets/sword.wgitem' already exists");
            check("sources/bad.lines", "bad.lines has a line without a value");
            check("sources/a.png", "no importer reads this file");
            check("sources/missing.lines", "cannot read the file");
            EXPECT_FALSE(m_files.get_info("project:/assets/free.wgitem"));
        }

        TEST_F(ImportTest, RejectsDuplicateRegistrations) {
            Diagnostics diagnostics;
            EXPECT_FALSE(m_asset_types.add<ItemSource>("wgother", diagnostics));
            EXPECT_FALSE(m_asset_types.add<UnknownSource>("wgitem", diagnostics));
            EXPECT_FALSE(m_importers.add(m_importer, diagnostics));
            EXPECT_FALSE(m_processors.add(schema_tools::description_of<ItemSource>(), m_processor, diagnostics));
            EXPECT_EQ(diagnostics.items.size(), 4u);
            EXPECT_NE(diagnostics.to_string().find("use the same extension .wgitem"), std::string::npos);
        }

        TEST_F(ImportTest, IndexReadsOnlyChangedFiles) {
            write_item(1, "{ children: [" + to_text(2) + "] }");
            write_item(2, "{}");
            write_note(3, "{ item: " + to_text(2) + " }");
            write_text("assets/readme.txt", "not an asset");
            asset_tools::ContentIndex index;
            ASSERT_TRUE(scan(index));
            EXPECT_EQ(index.get_read_count(), 3u);
            EXPECT_EQ(index.find_users(make_id(2)), (std::vector<AssetId>{make_id(1), make_id(3)}));
            ASSERT_TRUE(index.save(m_files, "project:/.wmoge/index"));

            asset_tools::ContentIndex next;
            next.load(m_files, "project:/.wmoge/index");
            write_item(2, "{ value: 12345 }");
            ASSERT_TRUE(m_files.remove_file("project:/assets/3.wgnote"));
            ASSERT_TRUE(scan(next));
            EXPECT_EQ(next.get_read_count(), 1u);
            EXPECT_EQ(next.get_entries().size(), 2u);
            ASSERT_NE(next.find(make_id(1)), nullptr);
            EXPECT_EQ(next.find(make_id(1))->path, "project:/assets/1.wgitem");
            EXPECT_EQ(next.find_users(make_id(2)), std::vector<AssetId>{make_id(1)});

            // A damaged index is the same as none.
            write_text(".wmoge/index", "damaged");
            next.load(m_files, "project:/.wmoge/index");
            EXPECT_TRUE(next.get_entries().empty());
        }

        TEST_F(ImportTest, IndexReportsAllProblems) {
            write_item(1, "{}");
            write_text("assets/copy.wgitem", read_text("project:/assets/1.wgitem"));
            write_text("assets/wrong.wgnote", read_text("project:/assets/1.wgitem"));
            write_text("assets/broken.wgitem", "type: [");
            write_text("assets/no_id.wgitem", "type: wmoge.asset_test.Item\nversion: 1\n");
            asset_tools::ContentIndex index;
            std::string               text;
            EXPECT_FALSE(scan(index, &text));
            EXPECT_NE(text.find("has the same ID"), std::string::npos) << text;
            EXPECT_NE(text.find("this extension belongs to wmoge.asset_test.Note"), std::string::npos) << text;
            EXPECT_NE(text.find("broken.wgitem"), std::string::npos) << text;
            EXPECT_NE(text.find("no_id.wgitem"), std::string::npos) << text;
        }

    } // namespace

} // namespace wmoge::asset_test
