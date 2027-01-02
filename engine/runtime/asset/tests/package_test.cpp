// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "asset_test_utils.hpp"

#include <wmoge/asset/manifest.generated.hpp>
#include <wmoge/asset/package_format.hpp>

namespace wmoge::asset_test {

    namespace {

        class PackageTest : public AssetTest {
        protected:
            [[nodiscard]] Bytes read_all(StringView path) {
                const auto file = m_files.open(path);
                EXPECT_TRUE(file.is_ok());
                Bytes data(m_files.get_size(file.value()));
                EXPECT_TRUE(m_files.read(file.value(), 0, data));
                m_files.close(file.value());
                return data;
            }

            [[nodiscard]] Status open_source() {
                PackageSource source(m_files);
                return source.open("test:/game.wgmanifest");
            }

            [[nodiscard]] std::string write_failure() {
                serialization_tools::Diagnostics diagnostics;
                EXPECT_FALSE(m_writer.write(m_files, "test:/", "failed", diagnostics));
                EXPECT_FALSE(m_files.get_info("test:/failed.wgpak"));
                return diagnostics.to_string();
            }
        };

        TEST_F(PackageTest, WritesEqualFilesInAnyOrder) {
            add_item(1, {2}, {make_bytes(300'000, 1)});
            add_item(2);
            add_item(3);
            m_writer.add_name("a", make_id(1));
            m_writer.add_name("b", make_id(2));
            write_package();
            const Bytes package  = read_all("test:/game.wgpak");
            const Bytes manifest = read_all("test:/game.wgmanifest");
            m_writer             = {};
            add_item(3);
            add_item(2);
            add_item(1, {2}, {make_bytes(300'000, 1)});
            m_writer.add_name("b", make_id(2));
            m_writer.add_name("a", make_id(1));
            write_package();
            EXPECT_EQ(read_all("test:/game.wgpak"), package);
            EXPECT_EQ(read_all("test:/game.wgmanifest"), manifest);

            PackageSource source(m_files);
            ASSERT_TRUE(source.open("test:/game.wgmanifest"));
            EXPECT_EQ(source.get_manifest().packages.view()[0].size, package.size());
            EXPECT_EQ(source.get_manifest().assets.count, 3u);
            EXPECT_EQ(source.get_manifest().names.count, 2u);
        }

        TEST_F(PackageTest, ReportsAllProblems) {
            add_item(1, {8, 9});
            add_item(2);
            m_writer.add("test:/cooked/2.wgcooked");
            m_writer.add("test:/cooked/missing.wgcooked");
            m_writer.add_name("a", make_id(2));
            m_writer.add_name("a", make_id(1));
            m_writer.add_name("b", make_id(7));
            const std::string text = write_failure();
            for (const std::string& part :
                 {"needs " + to_text(8),
                  "needs " + to_text(9),
                  to_text(2) + " was added twice",
                  std::string("missing.wgcooked"),
                  std::string("the names 'a' and 'a'"),
                  "the name 'b' belongs to " + to_text(7)}) {
                EXPECT_NE(text.find(part), std::string::npos) << part << "\n" << text;
            }
        }

        TEST_F(PackageTest, RejectsPackagesOfOtherBuilds) {
            add_item(1);
            write_package();
            EXPECT_TRUE(open_source());
            const Bytes manifest = read_all("test:/game.wgmanifest");
            const Bytes package  = read_all("test:/game.wgpak");
            add_item(2);
            write_package();
            ASSERT_TRUE(m_files.write_file("test:/game.wgmanifest", manifest));
            EXPECT_EQ(open_source(), StatusCode::VersionMismatch);

            Bytes other = package;
            other[8] ^= byte{1};
            ASSERT_TRUE(m_files.write_file("test:/game.wgpak", other));
            EXPECT_EQ(open_source(), StatusCode::VersionMismatch);
            other = package;
            other[4] ^= byte{1};
            ASSERT_TRUE(m_files.write_file("test:/game.wgpak", other));
            EXPECT_EQ(open_source(), StatusCode::VersionMismatch);
            other = package;
            other[0] ^= byte{1};
            ASSERT_TRUE(m_files.write_file("test:/game.wgpak", other));
            EXPECT_EQ(open_source(), StatusCode::CorruptData);
            ASSERT_TRUE(m_files.remove_file("test:/game.wgpak"));
            EXPECT_EQ(open_source(), StatusCode::NotFound);

            Bytes damaged = manifest;
            damaged[damaged.size() / 2] ^= byte{1};
            ASSERT_TRUE(m_files.write_file("test:/game.wgmanifest", damaged));
            EXPECT_EQ(open_source(), StatusCode::CorruptData);
        }

        TEST_F(PackageTest, RejectsCyclesOfOrdinaryReferences) {
            add_item(1, {2});
            add_item(2, {3});
            add_item(3, {1});
            write_package();
            PackageSource source(m_files);
            ASSERT_TRUE(source.open("test:/game.wgmanifest"));
            AssetSystem system(*m_async_io, m_files, *m_jobs, m_types, m_loaders);
            EXPECT_EQ(system.initialize({.source = &source}), StatusCode::CorruptData);
        }

        TEST_F(PackageTest, ChecksCookedFiles) {
            ddc::AssetContent content{.id = make_id(1), .type = "x", .description = make_bytes(100, 1)};
            content.parts        = {make_bytes(600'000, 1)};
            content.dependencies = {{make_id(9), {}, true}, {make_id(2), {}, false}};
            Bytes file;
            ASSERT_TRUE(ddc::build_cooked_file(content, file));
            ASSERT_TRUE(m_files.write_file("test:/a.wgcooked", file));
            ddc::CookedTable table;
            ASSERT_TRUE(table.read(m_files, "test:/a.wgcooked"));
            EXPECT_EQ(table.get_id(), make_id(1));
            EXPECT_EQ(table.get().pieces.count, 2u);
            EXPECT_EQ(table.get().blocks.count, 4u);
            EXPECT_EQ(table.get().dependencies.count, 2u);
            EXPECT_EQ(table.get_data_offset() % 64, 0u);

            Bytes damaged = file;
            damaged[100] ^= byte{1};
            ASSERT_TRUE(m_files.write_file("test:/a.wgcooked", damaged));
            EXPECT_EQ(table.read(m_files, "test:/a.wgcooked"), StatusCode::CorruptData);
            damaged = file;
            damaged.pop_back();
            ASSERT_TRUE(m_files.write_file("test:/a.wgcooked", damaged));
            EXPECT_EQ(table.read(m_files, "test:/a.wgcooked"), StatusCode::CorruptData);
            content.parts.push_back({});
            EXPECT_EQ(ddc::build_cooked_file(content, file), StatusCode::InvalidArgument);
        }

    } // namespace

} // namespace wmoge::asset_test
