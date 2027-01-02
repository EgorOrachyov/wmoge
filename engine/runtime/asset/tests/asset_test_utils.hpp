// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_group.hpp>
#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/asset/package_source.hpp>
#include <wmoge/asset_test/fixture_source.generated.hpp>
#include <wmoge/cooking/package_writer.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/scratch_allocator.hpp>
#include <wmoge/ddc/cooked_file.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/serialization_tools/cooking.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <semaphore>
#include <string>
#include <thread>
#include <vector>

namespace wmoge::asset_test {

    using namespace asset;
    using Bytes = std::vector<byte>;

    /** @brief Runtime object of the test type. */
    class Item {
    public:
        u32                value       = 0;
        const ItemDesc*    description = nullptr;
        std::vector<Bytes> parts;           ///< Base part and levels.
        u32                level_count = 0; ///< Finished levels above the base part.
        bool               is_loaded   = false;
    };

} // namespace wmoge::asset_test

namespace wmoge::asset_test {

    class TextSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            text.append(message.text);
            text.push_back('\n');
        }

        std::string text;
    };

    [[nodiscard]] inline AssetId make_id(u8 value) {
        Uuid id;
        id.bytes[15] = value;
        id.bytes[0]  = static_cast<u8>(value * 37);
        return AssetId(id);
    }

    template<typename T>
    [[nodiscard]] PersistentId<T> make_ref(u8 value) {
        return PersistentId<T>(make_id(value).uuid());
    }

    /** @brief Bytes that compress well at the start and badly at the end. */
    [[nodiscard]] inline Bytes make_bytes(usize size, u32 seed) {
        Bytes data(size);
        for (usize i = size / 2; i < size; ++i) {
            seed    = seed * 1'664'525 + 1'013'904'223;
            data[i] = static_cast<byte>(seed >> 24);
        }

        return data;
    }

    /** @brief Loader of `Item` with controls for tests. */
    class ItemLoader final : public AssetLoader {
    public:
        explicit ItemLoader(Allocator& allocator)
            : m_items(allocator) {}

        [[nodiscard]] Status initialize(usize capacity) {
            return m_items.try_reserve(capacity, WG_ALLOC_META("test items"));
        }

        [[nodiscard]] const Item& get(Handle<Item> handle) const { return m_items.get(handle); }
        [[nodiscard]] usize size() const { return m_items.size(); }

        RawHandle reserve(AssetIndex) noexcept override { return to_raw_handle(m_items.try_emplace()); }

        Status prepare(const LoadContext& load) noexcept override {
            entered.release();
            if (is_blocking) {
                gate.acquire();
            }

            EXPECT_NE(load.scratch, nullptr);
            EXPECT_EQ(reinterpret_cast<std::uintptr_t>(load.part.data()) % 64, 0u);
            const auto& description = load.get_description<ItemDesc>();
            Item&       item        = m_items.get(to_handle<Item>(load.handle));
            if (load.level) {
                EXPECT_EQ(item.parts.size(), load.level);
            } else {
                EXPECT_TRUE(item.parts.empty());
                item.value       = description.value;
                item.description = &description;
            }

            item.parts.emplace_back(load.part.begin(), load.part.end());
            return load.level && load.level == failing_level ? StatusCode::CorruptData : StatusCode::Ok;
        }

        Result<LoadStep> finish(const LoadContext& load) noexcept override {
            EXPECT_EQ(load.scratch, nullptr);
            Item& item = m_items.get(to_handle<Item>(load.handle));
            if (item.value == failing_value) {
                return Status(StatusCode::Unsupported);
            }

            if (load.level && count_levels() >= max_levels) {
                return Status(StatusCode::OutOfCapacity);
            }

            if (pending_steps) {
                --pending_steps;
                return LoadStep::Pending;
            }

            item.is_loaded   = true;
            item.level_count = load.level;
            finished.push_back({item.value, load.level});
            return LoadStep::Done;
        }

        u64 get_memory_size(RawHandle handle) const noexcept override {
            u64 size = 0;
            for (const Bytes& part : m_items.get(to_handle<Item>(handle)).parts) {
                size += part.size();
            }

            return size;
        }

        void trim(RawHandle handle, u32 level) noexcept override {
            Item& item = m_items.get(to_handle<Item>(handle));
            EXPECT_GE(item.parts.size(), level + 1);
            item.parts.resize(level + 1);
            item.level_count = std::min(item.level_count, level);
        }

        void unload(RawHandle handle) noexcept override {
            Item& item = m_items.get(to_handle<Item>(handle));
            unloaded.push_back(item.value);
            item = {};
        }

        void free_slot(RawHandle handle) noexcept override {
            EXPECT_TRUE(m_items.get(to_handle<Item>(handle)).parts.empty());
            m_items.destroy(to_handle<Item>(handle));
        }

        /** @brief Return the number of finished levels above the base parts. */
        [[nodiscard]] usize count_levels() const {
            usize count = 0;
            m_items.for_each([&](Handle<Item>, const Item& item) { count += item.level_count; });
            return count;
        }

        std::vector<std::pair<u32, u32>> finished; ///< Values and levels in order.
        std::vector<u32>                 unloaded; ///< Values in order.
        std::atomic<bool>                is_blocking{false};
        std::counting_semaphore<>        entered{0};
        std::counting_semaphore<>        gate{0};
        u32                              failing_level = 0;
        u32                              failing_value = ~u32{0};
        u32                              pending_steps = 0;
        usize                            max_levels    = ~usize{0}; ///< Levels of all items that have room.

    private:
        BoundedPool<Item> m_items;
    };

    /** @brief Collects cooked files for a package. */
    class PackageWriter {
    public:
        void add(std::string path) { m_paths.push_back(std::move(path)); }
        void add_name(std::string name, AssetId id) { m_names.push_back({std::move(name), id}); }

        [[nodiscard]] bool write(
            io::FileSystem&                   files,
            StringView                        folder,
            StringView                        name,
            serialization_tools::Diagnostics& diagnostics
        ) {
            std::vector<ddc::CookedEntry> entries;
            for (const std::string& path : m_paths) {
                ddc::CookedEntry& entry = entries.emplace_back();
                entry.path              = path;
                if (!entry.table.read(files, path)) {
                    diagnostics.add(0, {}, "cannot read " + path);
                    entries.pop_back();
                }
            }

            return cooking::write_package(files, entries, m_names, folder, name, diagnostics);
        }

    private:
        std::vector<std::string>     m_paths;
        std::vector<ddc::PublicName> m_names;
    };

    /** @brief Provides a folder with one package and an asset system that reads it. */
    class AssetTest : public ::testing::Test {
    protected:
        void SetUp() override {
            m_sequence = memory::get_allocation_sequence();
            ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
            char       buffer[1'024];
            const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
            ASSERT_TRUE(folder.is_ok());
            const std::string path = std::string(folder.value()) + "/wmoge_asset_tests_data/"
                                     + ::testing::UnitTest::GetInstance()->current_test_info()->name();
            ASSERT_TRUE(m_files.initialize({.max_files = 64}));
            ASSERT_TRUE(m_files.add_root(
                {.name = "test", .folder = path, .access = io::RootAccess::ReadWrite, .create_if_missing = true}
            ));
            ASSERT_TRUE(m_async_io->initialize({}));
            ASSERT_TRUE(m_jobs->initialize({.background_worker_count = 2u}));
            ASSERT_TRUE(schema::register_asset_test(m_types));
            ASSERT_TRUE(m_items->initialize(256));
            ASSERT_TRUE(m_loaders.add<Item>(*m_items));
            ASSERT_TRUE(m_loaders.add_data<Note>());
        }

        void TearDown() override {
            m_system.reset();
            m_source.reset();
            EXPECT_EQ(m_items->size(), 0u);
            m_items.reset();
            m_jobs.reset();
            m_async_io.reset();
            m_files.shutdown();
            log::shutdown();
            EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
        }

        /** @brief Cook an object and add it to the next package. */
        template<typename Source>
        void add(u8 id, Source object, std::vector<Bytes> parts = {}) {
            ddc::AssetContent                content{.id = make_id(id), .parts = std::move(parts)};
            const reflection::ObjectView     view(object);
            serialization_tools::Diagnostics diagnostics;
            content.type = std::string(view.type().name);
            ASSERT_TRUE(serialization_tools::cook_object(view, {}, content.description, diagnostics))
                << diagnostics.to_string();
            for (const reflection::AssetRef& reference : reflection::collect_asset_refs(view)) {
                content.dependencies.push_back({AssetId(reference.id), reference.type, reference.on_demand});
            }

            add_content(id, content);
        }

        void add_content(u8 id, const ddc::AssetContent& content) {
            Bytes file;
            ASSERT_TRUE(ddc::build_cooked_file(content, file));
            const std::string path = "test:/cooked/" + std::to_string(id) + ".wgcooked";
            ASSERT_TRUE(m_files.write_file(path, file, io::Durability::Rebuildable));
            m_writer.add(path);
        }

        /** @brief Add an item with the given ordinary references. Its value equals its ID. */
        void add_item(u8 id, std::vector<u8> children = {}, std::vector<Bytes> parts = {make_bytes(100, 1)}) {
            ItemSource item{.value = id, .label = "item " + std::to_string(id)};
            for (const u8 child : children) {
                item.children.push_back(make_ref<Item>(child));
            }

            add(id, item, std::move(parts));
        }

        void write_package() {
            serialization_tools::Diagnostics diagnostics;
            ASSERT_TRUE(m_writer.write(m_files, "test:/", "game", diagnostics)) << diagnostics.to_string();
        }

        void open(AssetSystemDesc desc = {}) {
            write_package();
            reopen(desc);
        }

        void reopen(AssetSystemDesc desc = {}) {
            m_source = std::make_unique<PackageSource>(m_files);
            ASSERT_TRUE(m_source->open("test:/game.wgmanifest"));
            m_system    = std::make_unique<AssetSystem>(*m_async_io, m_files, *m_jobs, m_types, m_loaders);
            desc.source = m_source.get();
            ASSERT_TRUE(m_system->initialize(desc));
        }

        /** @brief Update until the condition is true. */
        template<typename Condition>
        [[nodiscard]] bool update_until(Condition condition) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            while (!condition()) {
                if (std::chrono::steady_clock::now() > end) {
                    return false;
                }

                m_system->update();
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }

            return true;
        }

        [[nodiscard]] AssetState wait(const AssetGroup& group) {
            EXPECT_TRUE(update_until([&] { return group.get_state() != AssetState::Loading; }));
            return group.get_state();
        }

        [[nodiscard]] bool wait_idle() {
            return update_until([&] {
                const AssetStats stats = m_system->get_stats();
                return !stats.active_loads && !stats.waiting_loads;
            });
        }

        [[nodiscard]] AssetIndex find(u8 id) const { return m_system->find(make_id(id)); }
        [[nodiscard]] AssetState get_state(u8 id) const { return m_system->get_state(find(id)); }
        [[nodiscard]] const Item& get_item(u8 id) const { return m_items->get(m_system->get_handle<Item>(find(id))); }

        [[nodiscard]] std::string get_failure(u8 id) const {
            char buffer[512];
            return std::string(m_system->format_failure(find(id), buffer));
        }

        [[nodiscard]] static std::string to_text(u8 id) { return fmt::format("{}", make_id(id).uuid()); }

        /** @brief Change bytes of the package in the first place where they occur. */
        void damage_package(Span<const byte> pattern) {
            const auto file = m_files.open("test:/game.wgpak");
            ASSERT_TRUE(file.is_ok());
            Bytes data(m_files.get_size(file.value()));
            ASSERT_TRUE(m_files.read(file.value(), 0, data));
            m_files.close(file.value());
            const auto it = std::search(data.begin(), data.end(), pattern.begin(), pattern.end());
            ASSERT_NE(it, data.end());
            *it ^= byte{0xFF};
            ASSERT_TRUE(m_files.write_file("test:/game.wgpak", data, io::Durability::Rebuildable));
        }

        SystemAllocator                  m_allocator;
        TextSink                         m_sink;
        u64                              m_sequence = 0;
        io::FileSystem                   m_files;
        std::unique_ptr<io::AsyncIo>     m_async_io = std::make_unique<io::AsyncIo>(m_files);
        std::unique_ptr<jobs::JobSystem> m_jobs     = std::make_unique<jobs::JobSystem>();
        const schema::Type*              m_type_storage[32]{};
        schema::TypeRegistry             m_types{m_type_storage};
        LoaderRegistry                   m_loaders;
        std::unique_ptr<ItemLoader>      m_items = std::make_unique<ItemLoader>(m_allocator);
        PackageWriter                    m_writer;
        std::unique_ptr<PackageSource>   m_source;
        std::unique_ptr<AssetSystem>     m_system;
    };

} // namespace wmoge::asset_test
