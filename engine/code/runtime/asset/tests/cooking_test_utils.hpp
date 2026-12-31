// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "asset_test_utils.hpp"

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/asset_tools/content_index.hpp>
#include <wmoge/asset_tools/importer.hpp>
#include <wmoge/cooking/asset_tool.hpp>
#include <wmoge/cooking/content_cooker.hpp>
#include <wmoge/ddc/cache_source.hpp>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <sstream>

namespace wmoge::asset_test {

    using serialization_tools::Diagnostics;

    /** @brief Reads text files with one item per line, such as `sword=5`. */
    class LineImporter final : public asset_tools::Importer {
    public:
        [[nodiscard]] static bool parse(Span<const byte> source, std::map<std::string, u32>& out_lines) {
            std::istringstream text(std::string(reinterpret_cast<const char*>(source.data()), source.size()));
            for (std::string line; std::getline(text, line);) {
                const usize separator = line.find('=');
                if (separator == std::string::npos) {
                    return false;
                }

                out_lines[line.substr(0, separator)] = static_cast<u32>(std::stoul(line.substr(separator + 1)));
            }

            return true;
        }

        [[nodiscard]] StringView get_name() const override { return "test.lines"; }
        [[nodiscard]] bool can_import(StringView extension) const override { return extension == "lines"; }
        [[nodiscard]] const schema_tools::Description* get_settings_type() const override {
            return &schema_tools::description_of<ItemImport>();
        }

        [[nodiscard]] bool inspect(
            Span<const byte>                        source,
            StringView                              file_name,
            std::vector<asset_tools::ImportedPart>& out_parts,
            Diagnostics&                            diagnostics
        ) const override {
            std::map<std::string, u32> lines;
            if (!parse(source, lines)) {
                diagnostics.add(0, {}, std::string(file_name) + " has a line without a value");
                return false;
            }

            for (const auto& [name, value] : lines) {
                out_parts.push_back({.part = name, .name = name, .type = "wmoge.asset_test.Item"});
            }

            return true;
        }
    };

    /** @brief Cooks items from their fields or from an imported line. */
    class ItemProcessor final : public cooking::AssetProcessor {
    public:
        using DeclareHook =
            std::function<void(const cooking::AssetView&, cooking::AssetInputs&, std::vector<cooking::DerivedAsset>&)>;
        using CookHook = std::function<void(const cooking::AssetView&, cooking::CookContext&, ItemSource&)>;

        [[nodiscard]] u32 get_version() const override { return version; }

        [[nodiscard]] bool declare(
            const cooking::AssetView&           asset,
            cooking::AssetInputs&               out_inputs,
            std::vector<cooking::DerivedAsset>& out_derived,
            Diagnostics&
        ) const override {
            if (on_declare) {
                on_declare(asset, out_inputs, out_derived);
            }

            return true;
        }

        [[nodiscard]] bool cook(const cooking::AssetView& asset, cooking::CookContext& context) const override {
            ++cook_count;
            ItemSource item = *static_cast<const ItemSource*>(asset.data.data());
            if (asset.import) {
                std::map<std::string, u32> lines;
                Bytes                      source;
                if (!context.read_file(asset.import->source, source) || !LineImporter::parse(source, lines)) {
                    return false;
                }

                item.value = lines[asset.import->part] * static_cast<const ItemImport*>(asset.settings->data())->scale;
            }

            if (on_cook) {
                on_cook(asset, context, item);
            }

            for (u32 level = 0; level < part_count; ++level) {
                context.add_part(make_bytes(1'000 + usize{level} * 300'000, item.value + level));
            }

            return context.set_description(reflection::ObjectView(item));
        }

        [[nodiscard]] bool
        cook_derived(const cooking::DerivedAsset& asset, cooking::CookContext& context) const override {
            ++derived_count;
            NoteSource note{.text = asset.kind + ":" + asset.key + ":" + std::to_string(asset.parameters.size())};
            return context.set_description(reflection::ObjectView(note));
        }

        mutable std::atomic<u32> cook_count{0};
        mutable std::atomic<u32> derived_count{0};
        u32                      version    = 1;
        u32                      part_count = 1;
        DeclareHook              on_declare;
        CookHook                 on_cook;
    };

    /** @brief Provides a project with asset files and everything needed to cook it. */
    class ContentTest : public AssetTest {
    protected:
        void SetUp() override {
            AssetTest::SetUp();
            char       buffer[1'024];
            const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
            ASSERT_TRUE(folder.is_ok());
            m_folder = std::filesystem::path(std::u8string(folder.value().begin(), folder.value().end()))
                       / "wmoge_asset_tests_data"
                       / (std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()) + "_project");
            std::filesystem::remove_all(m_folder);
            const std::u8string native = m_folder.u8string();
            ASSERT_TRUE(m_files.add_root(
                {.name              = "project",
                 .folder            = std::string(native.begin(), native.end()),
                 .access            = io::RootAccess::ReadWrite,
                 .create_if_missing = true}
            ));
            Diagnostics diagnostics;
            ASSERT_TRUE(m_asset_types.add<ItemSource>("wgitem", diagnostics));
            ASSERT_TRUE(m_asset_types.add<NoteSource>("wgnote", diagnostics));
            ASSERT_TRUE(m_importers.add(m_importer, diagnostics));
            ASSERT_TRUE(m_processors.add(schema_tools::description_of<ItemSource>(), m_processor, diagnostics));
            ASSERT_TRUE(m_workers->initialize(
                {.worker_mode = jobs::WorkerMode::Shared, .frame_worker_count = 3u, .allow_blocking_io = true}
            ));
        }

        void TearDown() override {
            m_system.reset();
            m_cache_source.reset();
            m_workers.reset();
            std::filesystem::remove_all(m_folder);
            AssetTest::TearDown();
        }

        void write_text(const std::string& location, const std::string& text) {
            const Span<const char> data(text);
            ASSERT_TRUE(m_files.write_file("project:/" + location, std::as_bytes(data)));
        }

        [[nodiscard]] std::string read_text(const std::string& path) {
            Bytes data;
            EXPECT_TRUE(asset_tools::read_file(m_files, path, data));
            return std::string(reinterpret_cast<const char*>(data.data()), data.size());
        }

        /** @brief Write an asset file such as `1.wgitem`. */
        void write_item(u8 id, const std::string& data) {
            const std::string text =
                "type: wmoge.asset_test.Item\nid: " + to_text(id) + "\nversion: 1\ndata: " + data + "\n";
            write_text("assets/" + std::to_string(id) + ".wgitem", text);
        }

        void write_note(u8 id, const std::string& data) {
            const std::string text =
                "type: wmoge.asset_test.Note\nid: " + to_text(id) + "\nversion: 1\ndata: " + data + "\n";
            write_text("assets/" + std::to_string(id) + ".wgnote", text);
        }

        void write_roots(const std::string& text) { write_text("assets/game.wgroots", text); }

        /** @brief Cook the project and return all problems as text. */
        [[nodiscard]] std::string cook(bool check_blocks = false, const std::string& target = "test") {
            m_processor.cook_count    = 0;
            m_processor.derived_count = 0;
            asset_tools::ProblemList       problems;
            const cooking::ContentCookDesc desc{
                .files         = m_files,
                .jobs          = *m_workers,
                .types         = m_asset_types,
                .importers     = m_importers,
                .processors    = m_processors,
                .content_roots = {"project"},
                .roots_file    = "game.wgroots",
                .target        = target,
                .check_blocks  = check_blocks,
            };
            const bool is_ok = cooking::cook_content(desc, m_result, problems);
            EXPECT_EQ(is_ok, problems.empty());
            return to_string(problems);
        }

        [[nodiscard]] static std::string to_string(const asset_tools::ProblemList& problems) {
            std::string text;
            for (const Diagnostics& diagnostics : problems) {
                text += diagnostics.to_string();
            }

            return text;
        }

        [[nodiscard]] bool scan(asset_tools::ContentIndex& index, std::string* out_problems = nullptr) {
            asset_tools::ProblemList problems;
            const bool               is_ok = index.scan(m_files, m_asset_types, {"project"}, problems);
            if (out_problems) {
                *out_problems = to_string(problems);
            }

            return is_ok;
        }

        /** @brief Start the runtime with the cooked files. */
        void open_cache() {
            m_cache_source = std::make_unique<ddc::CacheSource>();
            Diagnostics diagnostics;
            ASSERT_TRUE(m_cache_source->open(m_result.assets.entries, m_result.names, diagnostics))
                << diagnostics.to_string();
            m_system = std::make_unique<AssetSystem>(*m_async_io, m_files, *m_jobs, m_types, m_loaders);
            ASSERT_TRUE(m_system->initialize({.source = m_cache_source.get()}));
        }

        std::filesystem::path             m_folder;
        LineImporter                      m_importer;
        ItemProcessor                     m_processor;
        asset_tools::AssetTypeRegistry    m_asset_types;
        asset_tools::ImporterRegistry     m_importers;
        cooking::ProcessorRegistry        m_processors;
        std::unique_ptr<jobs::JobSystem>  m_workers = std::make_unique<jobs::JobSystem>();
        cooking::ContentCookResult        m_result;
        std::unique_ptr<ddc::CacheSource> m_cache_source;
    };

} // namespace wmoge::asset_test
