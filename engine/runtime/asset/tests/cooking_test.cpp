// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "cooking_test_utils.hpp"

namespace wmoge::asset_test {

    namespace {

        class CookingTest : public ContentTest {
        protected:
            void expect_counts(usize cooked, usize reused) const {
                EXPECT_EQ(m_result.assets.cooked_count, cooked);
                EXPECT_EQ(m_result.assets.reused_count, reused);
            }

            static void expect_contains(const std::string& text, const std::vector<std::string>& parts) {
                for (const std::string& part : parts) {
                    EXPECT_NE(text.find(part), std::string::npos) << part << "\n" << text;
                }
            }

            /** @brief Create a project with an imported item, a parent and a note. */
            void write_project() {
                write_text("sources/a.lines", "sword=5\n");
                write_text(
                    "assets/2.wgitem",
                    "type: wmoge.asset_test.Item\nid: " + to_text(2)
                        + "\nversion: 1\nimport: { importer: test.lines, source: sources/a.lines, part: sword }\n"
                );
                write_item(1, "{ value: 1, children: [" + to_text(2) + "], note: " + to_text(3) + " }");
                write_note(3, "{ text: hello }");
                write_item(4, "{ value: 4 }");
                write_roots("assets: [ { name: '1', path: 1.wgitem }, { name: ui/note, path: 3.wgnote } ]\n");
            }
        };

        TEST_F(CookingTest, CooksOnlyWhatChanged) {
            write_project();
            EXPECT_EQ(cook(), "");
            expect_counts(3, 0);
            EXPECT_EQ(m_result.assets.entries.size(), 3u);
            EXPECT_EQ(cook(), "");
            expect_counts(0, 3);
            EXPECT_EQ(m_processor.cook_count, 0u);

            // The format and the values of defaults do not matter.
            write_note(3, "{ text: 'hello', item: null } # comment");
            EXPECT_EQ(cook(), "");
            expect_counts(0, 3);

            write_text("sources/a.lines", "sword=60\n");
            EXPECT_EQ(cook(), "");
            expect_counts(1, 2);
            write_item(1, "{ value: 9, children: [" + to_text(2) + "], note: " + to_text(3) + " }");
            EXPECT_EQ(cook(), "");
            expect_counts(1, 2);
            m_processor.version = 2;
            EXPECT_EQ(cook(), "");
            expect_counts(2, 1);
            EXPECT_EQ(cook(false, "other"), "");
            expect_counts(3, 0);
            EXPECT_EQ(cook(), "");
            expect_counts(0, 3);
        }

        TEST_F(CookingTest, LoadsFromTheCache) {
            m_processor.part_count = 3;
            write_project();
            ASSERT_EQ(cook(), "");
            open_cache();
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add("1"_sid));
            ASSERT_TRUE(group.add("ui/note"_sid));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Ready);
            EXPECT_EQ(get_item(1).value, 1u);
            EXPECT_EQ(get_item(2).value, 5u);
            EXPECT_EQ(find(4), AssetIndex::Invalid);
            m_system->set_wanted_level(find(2), 2);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(2)) == 2; }));
            ASSERT_EQ(get_item(2).parts.size(), 3u);
            EXPECT_EQ(get_item(2).parts[2], make_bytes(601'000, 7));
        }

        TEST_F(CookingTest, CooksDamagedEntriesAgain) {
            write_item(1, "{ value: 1 }");
            write_roots("assets: [ { path: 1.wgitem } ]\n");
            ASSERT_EQ(cook(), "");
            const std::string path = m_result.assets.entries[0].path;
            Bytes             data;
            ASSERT_TRUE(asset_tools::read_file(m_files, path, data));
            const auto damage = [&](usize offset) {
                Bytes copy = data;
                copy[offset] ^= byte{0xFF};
                ASSERT_TRUE(m_files.write_file(path, copy, io::Durability::Rebuildable));
            };
            damage(100); // Table
            EXPECT_EQ(cook(), "");
            expect_counts(1, 0);
            damage(data.size() - 1); // Compressed blocks
            EXPECT_EQ(cook(true), "");
            expect_counts(1, 0);
            Bytes repaired;
            ASSERT_TRUE(asset_tools::read_file(m_files, path, repaired));
            EXPECT_EQ(repaired, data);
        }

        TEST_F(CookingTest, ReportsAllProblemsTogether) {
            write_item(1, "{ children: [" + to_text(9) + "], unknown_field: 1 }");
            write_item(2, "{ children: [" + to_text(9) + "] }");
            write_item(3, "{ note: " + to_text(2) + " }");
            write_item(4, "{ children: [" + to_text(5) + "] }");
            write_note(5, "{ item: " + to_text(4) + " }");
            write_item(6, "{ children: [" + to_text(7) + "] }");
            write_item(7, "{ children: [" + to_text(6) + "], later: " + to_text(7) + " }");
            write_roots(
                "assets: [ { path: 1.wgitem }, { path: 2.wgitem }, { path: 3.wgitem }, { path: 6.wgitem }, { path: "
                "missing.wgitem } ]\n"
            );
            const std::string text = cook();
            expect_contains(
                text,
                {"unknown_field",
                 "children[0]: the referenced asset " + to_text(9) + " does not exist",
                 "note: 'project:/assets/2.wgitem' has the type wmoge.asset_test.Item",
                 "'project:/assets/6.wgitem' -> 'project:/assets/7.wgitem' -> 'project:/assets/6.wgitem'",
                 "the asset 'missing.wgitem' does not exist"}
            );
        }

        TEST_F(CookingTest, AllowsCyclesLoadedOnDemand) {
            write_item(1, "{ children: [" + to_text(2) + "], later: " + to_text(1) + " }");
            write_item(2, "{ later: " + to_text(1) + " }");
            write_roots("assets: [ { path: 1.wgitem } ]\n");
            EXPECT_EQ(cook(), "");
        }

        TEST_F(CookingTest, RejectsUndeclaredInputs) {
            write_item(1, "{}");
            write_item(2, "{}");
            write_text("sources/secret.txt", "secret");
            write_roots("assets: [ { path: 1.wgitem }, { path: 2.wgitem } ]\n");
            m_processor.on_cook = [](const cooking::AssetView& asset, cooking::CookContext& context, ItemSource&) {
                Bytes              data;
                std::vector<Bytes> pieces;
                if (asset.id == make_id(1)) {
                    EXPECT_FALSE(context.read_file("sources/secret.txt", data));
                } else {
                    EXPECT_FALSE(context.read_asset(make_id(1), pieces));
                }
            };
            expect_contains(
                cook(),
                {"reads 'project:/sources/secret.txt' without declaring it",
                 "reads the asset " + to_text(1) + " without declaring it"}
            );
            EXPECT_TRUE(m_result.assets.entries.empty());
        }

        TEST_F(CookingTest, NoticesInputsThatChangeMeanwhile) {
            write_project();
            m_processor.on_declare = [&](const cooking::AssetView& asset, cooking::DeclareContext& context) {
                if (asset.id == make_id(1)) {
                    context.add_file("sources/b.txt");
                }
            };
            m_processor.on_cook = [&](const cooking::AssetView& asset, cooking::CookContext& context, ItemSource&) {
                Bytes data;
                if (asset.id == make_id(1)) {
                    write_text("sources/b.txt", "changed");
                    EXPECT_FALSE(context.read_file("sources/b.txt", data));
                }
            };
            write_text("sources/b.txt", "before");
            expect_contains(cook(), {"'project:/sources/b.txt' changed while it was cooked"});
        }

        TEST_F(CookingTest, CooksAssetInputsFirst) {
            for (u8 id = 1; id <= 20; ++id) {
                write_item(id, "{ value: " + std::to_string(id) + " }");
            }

            write_roots("assets: [ { path: 20.wgitem } ]\n");
            m_processor.on_declare = [](const cooking::AssetView& asset, cooking::DeclareContext& context) {
                const u8 id = asset.id.uuid().bytes[15];
                for (u8 input = 1; input < id; ++input) {
                    context.add_asset(make_id(input));
                }
            };
            m_processor.on_cook = [](const cooking::AssetView& asset, cooking::CookContext& context, ItemSource& item) {
                const u8 id = asset.id.uuid().bytes[15];
                for (u8 input = 1; input < id; ++input) {
                    std::vector<Bytes> pieces;
                    ASSERT_TRUE(context.read_asset(make_id(input), pieces));
                    ASSERT_EQ(pieces.size(), 2u);
                    ASSERT_EQ(pieces[1].size(), 1'000u);
                    item.value += input;
                }
            };
            EXPECT_EQ(cook(), "");
            expect_counts(20, 0);
            EXPECT_EQ(m_result.assets.entries.size(), 1u); // Inputs are not part of the game.
            write_item(10, "{ value: 100 }");
            EXPECT_EQ(cook(), "");
            expect_counts(11, 9);
        }

        TEST_F(CookingTest, ReadsOtherAssetFiles) {
            write_item(1, "{}");
            write_item(2, "{ value: 20 }");
            write_roots("assets: [ { path: 1.wgitem } ]\n");
            m_processor.on_declare = [](const cooking::AssetView& asset, cooking::DeclareContext& context) {
                if (asset.id == make_id(1)) {
                    static_cast<void>(context.add_document(make_id(2)));
                }
            };
            m_processor.on_cook = [](const cooking::AssetView&, cooking::CookContext& context, ItemSource& item) {
                const cooking::AssetView* const other = context.find_document(make_id(2));
                ASSERT_NE(other, nullptr);
                item.value = static_cast<const ItemSource*>(other->data.data())->value;
            };
            EXPECT_EQ(cook(), "");
            expect_counts(1, 0); // The other asset is only read.
            write_item(2, "{ value: 21 }");
            EXPECT_EQ(cook(), "");
            expect_counts(1, 0);

            // Problems of the other file are reported once and for that file.
            write_item(2, "{ other: 21 }");
            const std::string text = cook();
            expect_contains(text, {"2.wgitem:4: error: other: unknown field", "does not exist or has problems"});
            EXPECT_EQ(text.find("unknown field"), text.rfind("unknown field"));
        }

        TEST_F(CookingTest, ReportsAssetsThatNeedEachOther) {
            write_item(1, "{}");
            write_item(2, "{}");
            write_item(3, "{}");
            write_roots("assets: [ { path: 3.wgitem } ]\n");
            m_processor.on_declare = [](const cooking::AssetView& asset, cooking::DeclareContext& context) {
                const u8 id = asset.id.uuid().bytes[15];
                context.add_asset(make_id(id == 1 ? u8{2} : static_cast<u8>(id - 1)));
            };
            const std::string text = cook();
            expect_contains(
                text,
                {"assets need the contents of each other", "1.wgitem' -> 'project:/assets/2.wgitem' ->"}
            );
            EXPECT_EQ(m_processor.cook_count, 0u);
        }

        TEST_F(CookingTest, CooksDerivedAssetsSeparately) {
            usize parameter_size   = 1;
            m_processor.on_declare = [&](const cooking::AssetView& asset, cooking::DeclareContext& context) {
                if (asset.id == make_id(1)) {
                    for (const std::string key : {"a", "b"}) {
                        context.add_derived({
                            .kind       = "light",
                            .key        = key,
                            .type       = &schema_tools::description_of<NoteSource>(),
                            .parameters = Bytes(key == "a" ? parameter_size : 0),
                        });
                    }
                }
            };
            m_processor.on_cook = [](const cooking::AssetView& asset, cooking::CookContext&, ItemSource& item) {
                if (asset.id == make_id(1)) {
                    item.note = PersistentId<Note>(cooking::make_derived_id(asset.id, "light", "a").uuid());
                }
            };
            write_item(1, "{ value: 1 }");
            write_roots("assets: [ { path: 1.wgitem } ]\n");
            EXPECT_EQ(cook(), "");
            expect_counts(3, 0);
            EXPECT_EQ(m_result.assets.entries.size(), 3u);
            parameter_size = 2;
            EXPECT_EQ(cook(), "");
            expect_counts(1, 2);
            EXPECT_EQ(m_processor.derived_count, 1u);
            write_item(1, "{ value: 2 }");
            EXPECT_EQ(cook(), "");
            expect_counts(1, 2);
            EXPECT_EQ(m_processor.derived_count, 0u);
            open_cache();
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Ready);

            // Other assets must not refer to them.
            const Uuid light = cooking::make_derived_id(make_id(1), "light", "b").uuid();
            write_item(2, "{ note: " + fmt::format("{}", light) + ", children: [" + to_text(1) + "] }");
            write_roots("assets: [ { path: 2.wgitem } ]\n");
            EXPECT_NE(cook(), "");
        }

        TEST_F(CookingTest, GivesEqualPackagesWithAnyWorkerCount) {
            m_processor.part_count = 2;
            write_project();
            write_roots("assets: [ { path: 1.wgitem }, { path: 4.wgitem } ]\n");
            std::vector<std::string> packages;
            for (const u32 worker_count : {0u, 1u, 4u}) {
                m_workers = std::make_unique<jobs::JobSystem>();
                ASSERT_TRUE(m_workers->initialize({
                    .worker_mode             = jobs::WorkerMode::Shared,
                    .frame_worker_count      = worker_count,
                    .background_worker_count = 0u,
                    .allow_blocking_io       = true,
                }));
                ASSERT_EQ(cook(false, "t"), "");
                Diagnostics diagnostics;
                ASSERT_TRUE(
                    cooking::write_package(
                        m_files,
                        m_result.assets.entries,
                        m_result.names,
                        "test:/",
                        "game",
                        diagnostics
                    )
                );
                packages.push_back(read_text("test:/game.wgpak") + read_text("test:/game.wgmanifest"));
                ++m_processor.version;
            }

            EXPECT_EQ(packages[0], packages[1]);
            EXPECT_EQ(packages[0], packages[2]);
        }

        TEST_F(CookingTest, UsesEngineContent) {
            const auto write_shared = [&](const std::string& name, u8 id) {
                const std::string text =
                    "type: wmoge.asset_test.Item\nid: " + to_text(id) + "\nversion: 1\ndata: { value: 7 }\n";
                write_text("sdk/assets/" + name + ".wgitem", text);
            };
            write_shared("shared", 20);
            write_shared("named", 21);
            write_shared("unused", 22);
            write_item(1, "{ value: 1, children: [" + to_text(20) + "] }");
            write_roots("assets: [ { path: 1.wgitem }, { name: n, path: 'engine:/assets/named.wgitem' } ]\n");
            const std::u8string native = m_folder.u8string();
            const std::string   project(native.begin(), native.end());
            std::ostringstream  out;
            std::ostringstream  err;
            const auto          run = [&](const std::vector<std::string>& arguments) {
                const cooking::AssetToolTypes types{
                    .types      = m_asset_types,
                    .importers  = m_importers,
                    .processors = m_processors,
                    .engine     = project + "/sdk",
                };
                return cooking::run_asset_tool(arguments, types, out, err);
            };
            EXPECT_EQ(run({"package", project, "game.wgroots", project + "/package"}), 0) << err.str();
            expect_contains(out.str(), {"3 assets packaged"});

            // A copy needs its own ID.
            write_item(20, "{ value: 8 }");
            EXPECT_EQ(run({"scan", project}), 1);
            expect_contains(err.str(), {"project:/assets/20.wgitem", "'engine:/assets/shared.wgitem' has the same ID"});
        }

        TEST_F(CookingTest, RunsTheCommandLineTool) {
            write_text("sources/a.lines", "sword=5\n");
            const std::u8string native = m_folder.u8string();
            const std::string   project(native.begin(), native.end());
            std::string         output;
            std::string         errors;
            const auto          run = [&](const std::vector<std::string>& arguments) {
                std::ostringstream out;
                std::ostringstream err;
                const int          code =
                    cooking::run_asset_tool(arguments, {m_asset_types, m_importers, m_processors}, out, err);
                output = out.str();
                errors = err.str();
                return code;
            };
            EXPECT_EQ(run({}), 2);
            EXPECT_EQ(run({"cook", project}), 2);
            EXPECT_EQ(run({"scan", project, "--name", "a"}), 2);
            expect_contains(errors, {"usage:"});
            EXPECT_EQ(run({"import", project, "sources/a.lines", "--folder", "items"}), 0) << errors;
            expect_contains(output, {"created project:/assets/items/sword.wgitem"});
            write_roots("assets: [ { name: sword, path: items/sword.wgitem } ]\n");
            EXPECT_EQ(run({"scan", project}), 0) << errors;
            expect_contains(output, {"1 assets"});
            EXPECT_EQ(run({"cook", project, "game.wgroots"}), 0) << errors;
            expect_contains(output, {"1 assets cooked, 0 from the cache"});
            EXPECT_EQ(run({"package", project, "game.wgroots", project + "/package", "--name", "full"}), 0) << errors;
            expect_contains(output, {"0 assets cooked, 1 from the cache", "1 assets packaged"});
            PackageSource source(m_files);
            EXPECT_TRUE(source.open("project:/package/full.wgmanifest"));
            EXPECT_EQ(run({"cook", project, "other.wgroots"}), 1);
            expect_contains(errors, {"other.wgroots"});
        }

    } // namespace

} // namespace wmoge::asset_test
