// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "asset_test_utils.hpp"

#include <algorithm>
#include <random>

namespace wmoge::asset_test {

    namespace {

        TEST_F(AssetTest, LoadsAssetsWithDependencies) {
            add_item(1, {2, 3});
            add_item(2, {4});
            add_item(3, {4});
            add(4, ItemSource{.value = 4, .note = make_ref<Note>(5)});
            add(5, NoteSource{.text = "hello"});
            add_item(6);
            m_writer.add_name("ui/first", make_id(1));
            open();

            AssetGroup group(*m_system);
            EXPECT_EQ(group.get_state(), AssetState::Unloaded);
            EXPECT_TRUE(group.add(StringId::from_string("ui/first")));
            EXPECT_TRUE(group.request());
            EXPECT_EQ(group.get_state(), AssetState::Loading);
            EXPECT_TRUE(m_system->get_handle<Item>(find(4)));
            ASSERT_EQ(wait(group), AssetState::Ready);

            const Item& root = get_item(1);
            EXPECT_EQ(root.value, 1u);
            EXPECT_EQ(root.parts[0], make_bytes(100, 1));
            const auto label = root.description->label.view();
            EXPECT_EQ(StringView(label.data(), label.size()), "item 1");
            const Item& left   = m_items->get(root.description->children.view()[0].handle());
            const Item& right  = m_items->get(root.description->children.view()[1].handle());
            const Item& shared = m_items->get(left.description->children.view()[0].handle());
            EXPECT_EQ(left.value, 2u);
            EXPECT_EQ(right.value, 3u);
            EXPECT_EQ(shared.value, 4u);
            EXPECT_TRUE(shared.parts[0].empty());
            const auto text = m_system->get_data(shared.description->note.handle()).text.view();
            EXPECT_EQ(StringView(text.data(), text.size()), "hello");

            EXPECT_EQ(m_items->finished.size(), 4u);
            EXPECT_EQ(get_state(6), AssetState::Unloaded);
            EXPECT_FALSE(m_system->get_handle<Item>(find(6)));
            EXPECT_EQ(m_system->find(root.description->children.view()[0].handle()), find(2));
            EXPECT_FALSE(m_system->get_handle<Note>(find(1)));
        }

        TEST_F(AssetTest, SharesAssetsAndKeepsReleasedOnes) {
            add_item(1, {3});
            add_item(2, {3});
            add_item(3);
            open();
            AssetGroup first(*m_system);
            AssetGroup second(*m_system);
            ASSERT_TRUE(first.add(make_id(1)));
            ASSERT_TRUE(first.request());
            ASSERT_EQ(wait(first), AssetState::Ready);
            ASSERT_TRUE(second.add(make_id(2)));
            ASSERT_TRUE(second.request());
            ASSERT_EQ(wait(second), AssetState::Ready);
            EXPECT_EQ(m_items->finished.size(), 3u);

            first.release();
            EXPECT_EQ(m_system->get_stats().released_count, 1u);
            EXPECT_EQ(get_state(3), AssetState::Ready);
            ASSERT_TRUE(first.add(make_id(1)));
            ASSERT_TRUE(first.request());
            EXPECT_EQ(first.get_state(), AssetState::Ready);
            EXPECT_EQ(m_items->finished.size(), 3u);
            EXPECT_TRUE(m_items->unloaded.empty());
        }

        TEST_F(AssetTest, KeepsHandlesOfOnDemandReferences) {
            add(1, ItemSource{.value = 1, .later = make_ref<Item>(2)}, {make_bytes(10, 1)});
            add(2, ItemSource{.value = 2, .later = make_ref<Item>(1)}, {make_bytes(2'000, 1)});
            open({.memory_budget = 1'000});
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Ready);
            EXPECT_EQ(get_state(2), AssetState::Unloaded);
            const Handle<Item> handle = get_item(1).description->later.handle();
            ASSERT_TRUE(handle);
            EXPECT_FALSE(m_items->get(handle).is_loaded);

            AssetGroup later(*m_system);
            ASSERT_TRUE(later.add(handle));
            ASSERT_TRUE(later.request());
            ASSERT_EQ(wait(later), AssetState::Ready);
            EXPECT_EQ(m_items->get(handle).value, 2u);

            later.release();
            for (u32 i = 0; i < 3; ++i) {
                m_system->update();
            }

            EXPECT_EQ(get_state(2), AssetState::Unloaded);
            EXPECT_FALSE(m_items->get(handle).is_loaded);
            EXPECT_EQ(m_system->get_handle<Item>(find(2)), handle);
        }

        TEST_F(AssetTest, StreamsLevelsInOrder) {
            const std::vector<Bytes> parts =
                {make_bytes(100, 1), make_bytes(300'000, 2), make_bytes(700'000, 3), make_bytes(1'000'000, 4)};
            add_item(1, {}, parts);
            open();
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Ready);
            const AssetIndex   asset  = find(1);
            const Handle<Item> handle = m_system->get_handle<Item>(asset);
            EXPECT_EQ(m_system->get_level_count(asset), 3u);
            EXPECT_TRUE(wait_idle());
            EXPECT_EQ(m_system->get_loaded_level(asset), 0u);

            m_system->set_wanted_level(asset, 2);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(asset) == 2; }));
            EXPECT_TRUE(wait_idle());
            m_system->set_wanted_level(asset, 100, Priority::High);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(asset) == 3; }));
            const std::vector<std::pair<u32, u32>> expected = {{1, 0}, {1, 1}, {1, 2}, {1, 3}};
            EXPECT_EQ(m_items->finished, expected);
            EXPECT_EQ(m_system->get_handle<Item>(asset), handle);
            EXPECT_EQ(m_items->get(handle).parts, parts);
        }

        TEST_F(AssetTest, KeepsAssetsReadyAfterFailedLevels) {
            add_item(1, {}, {make_bytes(100, 1), make_bytes(100, 2), make_bytes(100, 3)});
            open();
            m_items->failing_level = 2;
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            m_system->set_wanted_level(find(1), 2);
            ASSERT_EQ(wait(group), AssetState::Ready);
            m_system->set_wanted_level(find(1), 2);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(1)) == 1; }));
            ASSERT_TRUE(wait_idle());
            EXPECT_EQ(m_system->get_loaded_level(find(1)), 1u);
            EXPECT_EQ(get_item(1).parts.size(), 2u);
            EXPECT_EQ(group.get_state(), AssetState::Ready);
            log::flush();
            EXPECT_NE(m_sink.text.find("Cannot load level 2"), std::string::npos);
        }

        TEST_F(AssetTest, CancelsLoadsAfterRunningWork) {
            add_item(1, {2}, {make_bytes(100'000, 1)});
            add_item(2, {}, {make_bytes(100'000, 1)});
            open();
            m_items->is_blocking = true;
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            ASSERT_TRUE(update_until([&] { return m_items->entered.try_acquire(); }));

            group.release();
            m_system->update();
            EXPECT_EQ(get_state(1), AssetState::Unloaded);
            EXPECT_GT(m_system->get_stats().staging_size, 0u);

            // Requesting it again waits for the end of the first load.
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            m_items->is_blocking = false;
            m_items->gate.release(2);
            ASSERT_EQ(wait(group), AssetState::Ready);
            EXPECT_EQ(m_system->get_stats().staging_size, 0u);
            EXPECT_EQ(m_items->finished.size(), 2u);
            EXPECT_FALSE(m_items->unloaded.empty());
        }

        TEST_F(AssetTest, UnloadsReleasedAssetsInOrder) {
            for (u8 i = 1; i <= 4; ++i) {
                add_item(i, i == 1 ? std::vector<u8>{4} : std::vector<u8>{}, {make_bytes(1'000, i)});
            }
            open({.memory_budget = 3'000});
            AssetGroup groups[] = {AssetGroup(*m_system), AssetGroup(*m_system), AssetGroup(*m_system)};
            for (u8 i = 0; i < 3; ++i) {
                ASSERT_TRUE(groups[i].add(make_id(static_cast<u8>(i + 1))));
                ASSERT_TRUE(groups[i].request());
                ASSERT_EQ(wait(groups[i]), AssetState::Ready);
            }
            m_system->update();
            EXPECT_TRUE(m_items->unloaded.empty());
            log::flush();
            EXPECT_NE(m_sink.text.find("Assets in use take"), std::string::npos);

            // Rendering can still use them during the next two updates.
            groups[1].release();
            groups[0].release();
            m_system->update();
            m_system->update();
            EXPECT_TRUE(m_items->unloaded.empty());
            m_system->update();
            const std::vector<u32> expected = {2, 1};
            EXPECT_EQ(m_items->unloaded, expected);
            EXPECT_EQ(get_state(4), AssetState::Ready);
            EXPECT_LE(m_system->get_stats().memory_size, 3'000u);
        }

        TEST_F(AssetTest, UnloadsUnusedAssetsOnRequest) {
            add_item(1, {3}, {make_bytes(100, 1)});
            add_item(2, {3}, {make_bytes(100, 2)});
            add_item(3, {}, {make_bytes(100, 3)});
            open();
            EXPECT_EQ(m_system->get_asset_count(), 3u);
            EXPECT_EQ(m_system->get_type(find(2)), schema::AssetTraits<Item>::TYPE);
            AssetGroup first(*m_system);
            AssetGroup second(*m_system);
            ASSERT_TRUE(first.add(make_id(1)));
            ASSERT_TRUE(second.add(make_id(2)));
            ASSERT_TRUE(first.request());
            ASSERT_TRUE(second.request());
            ASSERT_EQ(wait(first), AssetState::Ready);
            ASSERT_EQ(wait(second), AssetState::Ready);
            EXPECT_TRUE(m_system->unload_unused()) << "Everything is in use";

            first.release();
            EXPECT_FALSE(m_system->unload_unused()) << "Rendering can still use it";
            EXPECT_TRUE(m_items->unloaded.empty());
            ASSERT_TRUE(update_until([&] { return m_system->unload_unused(); }));
            EXPECT_EQ(m_items->unloaded, std::vector<u32>{1});
            EXPECT_EQ(get_state(3), AssetState::Ready);
            EXPECT_EQ(m_system->get_stats().loaded_count, 2u);
        }

        TEST_F(AssetTest, StreamsWithinTheMemoryBudget) {
            add_item(1, {}, {make_bytes(100, 1), make_bytes(4'000, 2)});
            add_item(2, {}, {make_bytes(100, 1), make_bytes(4'000, 2)});
            open({.memory_budget = 5'000});
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.add(make_id(2)));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Ready);
            m_system->set_wanted_level(find(1), 1);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(1)) == 1; }));

            // The level of the second asset waits until the first one gives its level up.
            m_system->set_wanted_level(find(2), 1);
            for (u32 i = 0; i < 50; ++i) {
                m_system->update();
            }
            EXPECT_EQ(m_system->get_loaded_level(find(2)), 0u);
            EXPECT_EQ(m_system->get_stats().waiting_loads, 1u);
            m_system->set_wanted_level(find(1), 0);
            EXPECT_EQ(m_system->get_loaded_level(find(1)), 1u);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(2)) == 1; }));
            EXPECT_EQ(m_system->get_loaded_level(find(1)), 0u);
            EXPECT_EQ(get_item(1).parts.size(), 1u);
        }

        TEST_F(AssetTest, MakesRoomInFullLoaders) {
            for (u8 id = 1; id <= 3; ++id) {
                add_item(id, {}, {make_bytes(100, 1), make_bytes(100, 2), make_bytes(100, 3)});
            }

            open();
            m_items->max_levels = 3;
            AssetGroup group(*m_system);
            AssetGroup other(*m_system);
            ASSERT_TRUE(group.add(find(1)));
            ASSERT_TRUE(group.add(find(2)));
            ASSERT_TRUE(other.add(find(3)));
            ASSERT_TRUE(group.request());
            ASSERT_TRUE(other.request());
            ASSERT_EQ(wait(group), AssetState::Ready);
            ASSERT_EQ(wait(other), AssetState::Ready);
            m_system->set_wanted_level(find(1), 2);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(1)) == 2; }));
            m_system->set_wanted_level(find(3), 1);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(3)) == 1; }));

            // Nothing can go, so the level waits without an error.
            m_system->set_wanted_level(find(2), 2);
            ASSERT_TRUE(wait_idle());
            EXPECT_EQ(m_system->get_loaded_level(find(2)), 0u);
            EXPECT_EQ(m_system->get_state(find(2)), AssetState::Ready);

            // Released objects go first, then levels that nobody wants.
            other.release();
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(2)) == 1; }));
            ASSERT_TRUE(wait_idle());
            EXPECT_EQ(get_state(3), AssetState::Unloaded);
            EXPECT_EQ(m_system->get_loaded_level(find(2)), 1u);
            m_system->set_wanted_level(find(1), 0);
            ASSERT_TRUE(update_until([&] { return m_system->get_loaded_level(find(2)) == 2; }));
            EXPECT_EQ(m_system->get_loaded_level(find(1)), 0u);
        }

        TEST_F(AssetTest, ReportsTheChainOfFailures) {
            add_item(1, {2});
            add_item(2, {3, 4});
            add_item(3, {}, {make_bytes(600'000, 77)});
            add_item(4);
            write_package();
            const Bytes part = make_bytes(600'000, 77);
            damage_package(Span<const byte>(part).last(64));
            reopen();
            AssetGroup group(*m_system);
            AssetGroup other(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Failed);
            EXPECT_EQ(group.get_failure(), StatusCode::CorruptData);
            EXPECT_EQ(group.get_failed_asset(), find(1));
            const std::string expected = fmt::format(
                "Asset {} failed: {}, needed by {}, needed by {}",
                to_text(3),
                Status(StatusCode::CorruptData),
                to_text(2),
                to_text(1)
            );
            EXPECT_EQ(get_failure(1), expected);

            // Later requests of the failed asset fail at once, and unrelated ones work.
            ASSERT_TRUE(other.add(make_id(2)));
            ASSERT_TRUE(other.request());
            EXPECT_EQ(other.get_state(), AssetState::Failed);
            other.release();
            ASSERT_TRUE(other.add(make_id(4)));
            ASSERT_TRUE(other.request());
            EXPECT_EQ(wait(other), AssetState::Ready);

            // Nothing remembers the failure after everybody let go.
            group.release();
            EXPECT_EQ(get_state(1), AssetState::Unloaded);
            ASSERT_TRUE(group.add(make_id(3)));
            ASSERT_TRUE(group.request());
            EXPECT_EQ(group.get_state(), AssetState::Loading);
            EXPECT_EQ(wait(group), AssetState::Failed);
        }

        TEST_F(AssetTest, FailsWhenLoadersFail) {
            add_item(1, {2});
            add_item(2);
            add(3, UnknownSource{.value = 1});
            open();
            m_items->failing_value = 2;
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Failed);
            EXPECT_EQ(group.get_failure(), StatusCode::Unsupported);
            ASSERT_TRUE(wait_idle());
            EXPECT_EQ(std::ranges::count(m_items->unloaded, 2u), 1);

            AssetGroup unknown(*m_system);
            ASSERT_TRUE(unknown.add(make_id(3)));
            ASSERT_TRUE(unknown.request());
            EXPECT_EQ(unknown.get_state(), AssetState::Failed);
            EXPECT_EQ(unknown.get_failure(), StatusCode::VersionMismatch);
        }

        TEST_F(AssetTest, NamesReferencesWithoutLoader) {
            add_item(1, {2});
            add(2, ItemSource{.value = 2, .unknown = make_ref<Unknown>(3)});
            add(3, UnknownSource{.value = 3});
            open();
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            EXPECT_EQ(group.get_state(), AssetState::Failed);
            const std::string expected = fmt::format(
                "Asset {} failed: {}, needed by {}, needed by {}",
                to_text(3),
                Status(StatusCode::VersionMismatch),
                to_text(2),
                to_text(1)
            );
            EXPECT_EQ(get_failure(1), expected);
            EXPECT_EQ(m_items->size(), 2u);
        }

        TEST_F(AssetTest, RejectsUnknownAssets) {
            add_item(1);
            open({.max_group_entries = 1});
            AssetGroup group(*m_system);
            EXPECT_EQ(group.add(make_id(9)), StatusCode::NotFound);
            EXPECT_TRUE(group.add(make_id(1)));
            EXPECT_EQ(group.request(), StatusCode::NotFound);
            EXPECT_EQ(group.get_state(), AssetState::Unloaded);
            group.release();
            EXPECT_EQ(group.add(StringId::from_string("missing")), StatusCode::NotFound);
            group.release();
            EXPECT_TRUE(group.add(Handle<Item>()));
            EXPECT_TRUE(group.add(make_id(1)));
            EXPECT_EQ(group.add(make_id(1)), StatusCode::OutOfCapacity);
        }

        TEST_F(AssetTest, FinishesPendingLoadsLater) {
            add_item(1);
            open();
            m_items->pending_steps = 5;
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request());
            ASSERT_EQ(wait(group), AssetState::Ready);
            EXPECT_EQ(m_items->pending_steps, 0u);
        }

        TEST_F(AssetTest, LoadsManyAssetsWithLittleStagingMemory) {
            std::vector<u8> children;
            for (u8 i = 2; i < 60; ++i) {
                add_item(i, {}, {make_bytes(50'000, i)});
                children.push_back(i);
            }
            add_item(1, children);
            add_item(100, {}, {make_bytes(400'000, 1)});
            open({.staging_budget = 200'000, .max_loads = 7});
            AssetGroup group(*m_system);
            ASSERT_TRUE(group.add(make_id(1)));
            ASSERT_TRUE(group.request(Priority::Low));
            ASSERT_TRUE(group.request(Priority::High));
            ASSERT_EQ(wait(group), AssetState::Ready);
            for (const u8 child : children) {
                EXPECT_EQ(get_item(child).parts[0], make_bytes(50'000, child));
            }

            AssetGroup large(*m_system);
            ASSERT_TRUE(large.add(make_id(100)));
            ASSERT_TRUE(large.request());
            EXPECT_EQ(wait(large), AssetState::Failed);
            EXPECT_EQ(large.get_failure(), StatusCode::OutOfCapacity);
        }

        TEST_F(AssetTest, SurvivesRandomRequests) {
            constexpr u8 COUNT = 40;
            std::mt19937 random(5 + static_cast<u32>(GTEST_FLAG_GET(random_seed)));
            for (u8 i = 0; i < COUNT; ++i) {
                std::vector<u8> children;
                for (u8 k = static_cast<u8>(i + 1); k < COUNT && children.size() < 4; ++k) {
                    if (random() % 6 == 0) {
                        children.push_back(k);
                    }
                }
                add_item(i, children, {make_bytes(3'000, i), make_bytes(20'000, i), make_bytes(40'000, i)});
            }
            open({.memory_budget = 500'000, .staging_budget = 300'000, .max_loads = 8});

            std::vector<std::unique_ptr<AssetGroup>> groups;
            for (u32 i = 0; i < 6; ++i) {
                groups.push_back(std::make_unique<AssetGroup>(*m_system));
            }
            for (u32 step = 0; step < 6'000; ++step) {
                AssetGroup& group = *groups[random() % groups.size()];
                switch (random() % 5) {
                    case 0:
                        ASSERT_TRUE(group.add(make_id(static_cast<u8>(random() % COUNT))));
                        break;
                    case 1:
                        ASSERT_TRUE(group.request(static_cast<Priority>(random() % 3)));
                        break;
                    case 2:
                        if (random() % 4 == 0) {
                            group.release();
                        }
                        break;
                    case 3:
                        m_system->set_wanted_level(
                            find(static_cast<u8>(random() % COUNT)),
                            random() % 3,
                            static_cast<Priority>(random() % 3)
                        );
                        break;
                    default:
                        m_system->update();
                        break;
                }
                for (u8 i = 0; i < COUNT; ++i) {
                    if (get_state(i) == AssetState::Ready) {
                        const Item& item = get_item(i);
                        ASSERT_TRUE(item.is_loaded);
                        for (const auto& child : item.description->children) {
                            ASSERT_EQ(m_system->get_state(m_system->find(child.handle())), AssetState::Ready);
                        }
                    }
                }
            }
            for (const auto& group : groups) {
                if (group->get_state() != AssetState::Unloaded) {
                    ASSERT_TRUE(group->request());
                    EXPECT_EQ(wait(*group), AssetState::Ready);
                }
                group->release();
            }
            ASSERT_TRUE(update_until([&] { return !m_system->get_stats().active_loads; }));
            m_system->update();
            const AssetStats stats = m_system->get_stats();
            EXPECT_EQ(stats.waiting_loads, 0u);
            EXPECT_EQ(stats.staging_size, 0u);
            EXPECT_EQ(stats.loaded_count, stats.released_count);
            EXPECT_LE(stats.memory_size, 500'000u);
        }

        TEST_F(AssetTest, ShutsDownWhileLoading) {
            for (u8 i = 1; i < 20; ++i) {
                add_item(i, {}, {make_bytes(200'000, i), make_bytes(200'000, i)});
            }
            open({.max_loads = 8});
            {
                AssetGroup group(*m_system);
                for (u8 i = 1; i < 20; ++i) {
                    ASSERT_TRUE(group.add(make_id(i)));
                }
                ASSERT_TRUE(group.request());
                m_system->update();
                m_system->update();
            }
            m_system->shutdown();
        }

    } // namespace

} // namespace wmoge::asset_test
