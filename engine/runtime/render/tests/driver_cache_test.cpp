// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/io/file_system.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/render/driver_cache.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>

#include <cstring>
#include <filesystem>

namespace wmoge::render::test {

    namespace {

        constexpr StringView  PATH  = "test:/driver.wgcache";
        constexpr Fingerprint GAME  = {1, 2, 3};
        constexpr Fingerprint OTHER = {1, 2, 4};

        /** @brief Saves the pipelines of the render system that the fixture has created. */
        class DriverCacheTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                char       buffer[1024];
                const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(folder);
                const std::string path = std::string(folder.value()) + "/wmoge_driver_cache_test_data/"
                                         + ::testing::UnitTest::GetInstance()->current_test_info()->name();
                std::filesystem::remove_all(path);
                ASSERT_TRUE(m_files.initialize({.max_files = 4}));
                ASSERT_TRUE(m_files.add_root(
                    {.name = "test", .folder = path, .access = io::RootAccess::ReadWrite, .create_if_missing = true}
                ));
            }

            [[nodiscard]] std::vector<byte> read_file() {
                const auto        file = m_files.open(PATH);
                std::vector<byte> bytes(static_cast<usize>(m_files.get_size(file.value())));
                EXPECT_TRUE(m_files.read(file.value(), 0, bytes));
                m_files.close(file.value());
                return bytes;
            }

            void expect_ignored(const std::vector<byte>& bytes) {
                ASSERT_TRUE(m_files.write_file(PATH, bytes));
                DriverCache cache(m_allocator);
                cache.load(m_files, PATH);
                EXPECT_TRUE(cache.get_data().empty());
                EXPECT_FALSE(cache.is_complete(*m_device, GAME));
                log::flush();
                EXPECT_EQ(m_sink.count, 1u) << "The log explains why pipelines are compiled again";
                m_sink.count = 0;
            }

            io::FileSystem m_files;
        };

        TEST_F(DriverCacheTest, KnowsWhatItContains) {
            DriverCache cache(m_allocator);
            cache.load(m_files, PATH);
            EXPECT_TRUE(cache.get_data().empty()) << "The first start has no file";
            EXPECT_FALSE(cache.is_complete(*m_device, GAME));

            ASSERT_TRUE(cache.save(m_files, PATH, *m_device));
            cache.load(m_files, PATH);
            EXPECT_FALSE(cache.get_data().empty());
            EXPECT_FALSE(cache.is_complete(*m_device, GAME)) << "Pipelines may be missing";

            ASSERT_TRUE(cache.save(m_files, PATH, *m_device, &GAME));
            cache.load(m_files, PATH);
            EXPECT_TRUE(cache.is_complete(*m_device, GAME));
            EXPECT_FALSE(cache.is_complete(*m_device, OTHER));

            // Nothing is written without a change.
            ASSERT_TRUE(m_files.remove_file(PATH));
            ASSERT_TRUE(cache.save(m_files, PATH, *m_device, &GAME));
            EXPECT_FALSE(m_files.get_info(PATH));
        }

        TEST_F(DriverCacheTest, IgnoresDamagedFiles) {
            DriverCache cache(m_allocator);
            ASSERT_TRUE(cache.save(m_files, PATH, *m_device, &GAME));
            const std::vector<byte> file = read_file();
            ASSERT_GT(file.size(), 1'000u);

            std::vector<byte> damaged = file;
            damaged.back() ^= byte{1};
            expect_ignored(damaged);
            damaged = file;
            damaged.front() ^= byte{1};
            expect_ignored(damaged);
            expect_ignored({file.begin(), file.end() - 1});
            expect_ignored({file.begin(), file.begin() + 10});
            expect_ignored({});
        }

        TEST_F(DriverCacheTest, FillsTheNextDevice) {
            DriverCache cache(m_allocator);
            ASSERT_TRUE(cache.save(m_files, PATH, *m_device, &GAME));
            cache.load(m_files, PATH);

            const auto get_size = [&](Span<const byte> data) -> usize {
                di::ServiceRegistry  registry(m_allocator);
                di::ServiceContainer container(m_allocator);
                di::ServiceLifecycle lifecycle(m_allocator);
                EXPECT_TRUE(registry.initialize({}));
                rhi_vulkan::register_services(registry, {.needs_presentation = false, .pipeline_cache = data});
                registry.require<rhi::Device>();
                EXPECT_TRUE(container.construct(registry));
                EXPECT_TRUE(lifecycle.initialize(registry, container));
                auto& device = container.get<rhi::Device>();
                EXPECT_EQ(cache.is_complete(device, GAME), true) << "The key stays the same";
                return device.read_pipeline_cache({}).value();
            };
            const usize empty = get_size({});
            EXPECT_GT(get_size(cache.get_data()), empty + cache.get_data().size() / 2);

            // The driver rejects data of others.
            std::vector<byte> foreign(cache.get_data().begin(), cache.get_data().end());
            std::memset(foreign.data() + 8, 0x5A, 8);
            EXPECT_EQ(get_size(foreign), empty);
        }

    } // namespace

} // namespace wmoge::render::test
