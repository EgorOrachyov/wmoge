// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "world_test_utils.hpp"

namespace wmoge::world_test {

    namespace {

        constexpr StringId LOBBY    = StringId::from_string("lobby");
        constexpr StringId BASEMENT = StringId::from_string("basement");
        constexpr StringId ATTIC    = StringId::from_string("attic");
        constexpr StringId DOOR     = StringId::from_string("door");
        constexpr StringId SEQUENCE = StringId::from_string("sequence");

        class RegionTest : public WorldTest {
        protected:
            [[nodiscard]] World& create_ready(u32 max_entities = 16'384) {
                World& world = create(max_entities);
                EXPECT_TRUE(wait_until([&] { return world.get_status() == WorldStatus::Ready; }));
                return world;
            }

            /** @brief Damage the cooked file of an asset. */
            void damage(u8 id) {
                for (const ddc::CookedEntry& entry : m_result.assets.entries) {
                    if (entry.table.get_id() == make_id(id)) {
                        std::vector<byte> data;
                        ASSERT_TRUE(asset_tools::read_file(m_files, entry.path, data));
                        for (usize i = data.size() / 2; i < data.size(); ++i) {
                            data[i] ^= byte{0x5a};
                        }

                        ASSERT_TRUE(m_files.write_file(entry.path, data));
                    }
                }
            }
        };

        TEST_F(RegionTest, HighestRequestCounts) {
            start();
            World&     world = create_ready();
            const u32  base  = world.get_entities().get_entity_count();
            const auto count = [&] { return world.get_entities().get_entity_count() - base; };

            // A ready region is prepared completely, but the world does not contain it.
            ASSERT_TRUE(world.request_region(BASEMENT, RegionState::Ready, DOOR));
            EXPECT_EQ(world.get_region_state(BASEMENT), RegionState::Unloaded);
            ASSERT_TRUE(wait_for(world, BASEMENT, RegionState::Ready));
            EXPECT_EQ(count(), 0u);
            tick(world);
            EXPECT_EQ(get_journal(world).activated, std::vector{LOBBY});

            // Opening the door adds everything at once.
            ASSERT_TRUE(world.request_region(BASEMENT, RegionState::Active, DOOR));
            update();
            EXPECT_EQ(world.get_region_state(BASEMENT), RegionState::Active);
            EXPECT_EQ(count(), 100u);
            tick(world);
            EXPECT_EQ(get_journal(world).activated, (std::vector{LOBBY, BASEMENT}));

            // The door cannot unload a region that a sequence still needs.
            ASSERT_TRUE(world.request_region(BASEMENT, RegionState::Active, SEQUENCE));
            ASSERT_TRUE(world.release_region(BASEMENT, DOOR));
            update();
            EXPECT_EQ(count(), 100u);
            ASSERT_TRUE(world.request_region(BASEMENT, RegionState::Ready, DOOR));
            ASSERT_TRUE(world.release_region(BASEMENT, SEQUENCE));
            update();
            EXPECT_EQ(count(), 0u);
            ASSERT_TRUE(wait_for(world, BASEMENT, RegionState::Ready));
            ASSERT_TRUE(world.release_region(BASEMENT, DOOR));
            update();
            EXPECT_EQ(world.get_region_state(BASEMENT), RegionState::Unloaded);

            // The game may also take back the request of the scene.
            ASSERT_TRUE(world.release_region(LOBBY, START_REQUEST));
            update();
            EXPECT_EQ(world.get_region_state(LOBBY), RegionState::Unloaded);
            EXPECT_EQ(world.get_entities().get_entity_count(), 1u);
            EXPECT_EQ(world.get_status(), WorldStatus::Ready);
        }

        TEST_F(RegionTest, AddsLargeRegionsOverSeveralFrames) {
            start({.max_entities_per_frame = 200});
            World&    world = create_ready();
            const u32 base  = world.get_entities().get_entity_count();
            ASSERT_TRUE(world.request_region(ATTIC, RegionState::Ready, DOOR));
            ASSERT_TRUE(wait_for(world, ATTIC, RegionState::Ready));
            ASSERT_TRUE(world.request_region(ATTIC, RegionState::Active, DOOR));
            u32 frames = 0;
            for (u32 count = base; world.get_region_state(ATTIC) != RegionState::Active; ++frames) {
                ASSERT_LT(frames, 100u);
                update();
                const u32 added = world.get_entities().get_entity_count() - count;
                EXPECT_LT(added, 500u);
                count += added;
                tick(world);
                EXPECT_EQ(
                    get_journal(world).activated.size(),
                    world.get_region_state(ATTIC) == RegionState::Active ? 2u : 1u
                );
            }

            EXPECT_GE(frames, 4u);
            EXPECT_EQ(world.get_entities().get_entity_count(), base + 1'200);

            // Leaving in the middle removes the part that was added.
            ASSERT_TRUE(world.release_region(ATTIC, DOOR));
            update();
            EXPECT_EQ(world.get_entities().get_entity_count(), base);
            ASSERT_TRUE(world.request_region(ATTIC, RegionState::Active, DOOR));
            ASSERT_TRUE(wait_for(world, ATTIC, RegionState::Activating));
            EXPECT_GT(world.get_entities().get_entity_count(), base);
            ASSERT_TRUE(world.release_region(ATTIC, DOOR));
            update();
            EXPECT_EQ(world.get_region_state(ATTIC), RegionState::Unloaded);
            EXPECT_EQ(world.get_entities().get_entity_count(), base);
        }

        TEST_F(RegionTest, StopsLoadingAtAnyTime) {
            start();
            World&    world = create_ready();
            const u32 base  = world.get_entities().get_entity_count();
            for (u32 frames = 0; frames < 40; ++frames) {
                ASSERT_TRUE(world.request_region(ATTIC, RegionState::Active, DOOR));
                for (u32 i = 0; i < frames; ++i) {
                    update();
                }

                // Every third time, the region is needed again before the work has stopped.
                ASSERT_TRUE(world.release_region(ATTIC, DOOR));
                update();
                if (frames % 3 == 0) {
                    ASSERT_TRUE(world.request_region(ATTIC, RegionState::Active, DOOR));
                    ASSERT_TRUE(wait_for(world, ATTIC, RegionState::Active));
                    EXPECT_EQ(world.get_entities().get_entity_count(), base + 1'200);
                    ASSERT_TRUE(world.release_region(ATTIC, DOOR));
                }

                ASSERT_TRUE(wait_for(world, ATTIC, RegionState::Unloaded));
                EXPECT_EQ(world.get_entities().get_entity_count(), base);
            }
        }

        TEST_F(RegionTest, ReportsTheCauseOfAFailure) {
            start({}, [this] { damage(21); });
            World& world = create_ready();
            char   buffer[256];
            ASSERT_TRUE(world.request_region(BASEMENT, RegionState::Active, DOOR));
            EXPECT_EQ(world.format_failure(BASEMENT, buffer), "");
            ASSERT_TRUE(wait_for(world, BASEMENT, RegionState::Failed));
            const std::string text(world.format_failure(BASEMENT, buffer));
            EXPECT_NE(text.find(id_text(21)), std::string::npos) << text;
            EXPECT_NE(text.find(id_text(11)), std::string::npos) << text;

            // Other regions work, and the failed one can be left.
            ASSERT_TRUE(world.request_region(ATTIC, RegionState::Active, DOOR));
            ASSERT_TRUE(wait_for(world, ATTIC, RegionState::Active));
            EXPECT_EQ(world.get_region_state(BASEMENT), RegionState::Failed);
            ASSERT_TRUE(world.release_region(BASEMENT, DOOR));
            update();
            EXPECT_EQ(world.get_region_state(BASEMENT), RegionState::Unloaded);
        }

        TEST_F(RegionTest, ReportsAFullWorld) {
            start();
            World& world = create_ready(1'000);
            ASSERT_TRUE(world.request_region(ATTIC, RegionState::Active, DOOR));
            ASSERT_TRUE(wait_for(world, ATTIC, RegionState::Failed));
            char buffer[256];
            EXPECT_NE(world.format_failure(ATTIC, buffer), "");
            ASSERT_TRUE(world.request_region(BASEMENT, RegionState::Active, DOOR));
            EXPECT_TRUE(wait_for(world, BASEMENT, RegionState::Active));
        }

        TEST_F(RegionTest, ActivatesARegionWithoutObjects) {
            start();
            World& world = create_ready();
            ASSERT_TRUE(world.request_region("hall"_sid, RegionState::Active, DOOR));
            ASSERT_TRUE(wait_for(world, "hall"_sid, RegionState::Active));
            tick(world);
            EXPECT_EQ(get_journal(world).activated, (std::vector{LOBBY, "hall"_sid}));
            ASSERT_TRUE(world.release_region("hall"_sid, DOOR));
            update();
            EXPECT_EQ(world.get_region_state("hall"_sid), RegionState::Unloaded);
        }

        TEST_F(RegionTest, RejectsUnknownRegionsAndStates) {
            start();
            World& world = create();

            // The regions are not known yet.
            EXPECT_TRUE(world.request_region("kitchen"_sid, RegionState::Active, DOOR));
            EXPECT_TRUE(world.request_region(BASEMENT, RegionState::Active, DOOR));
            ASSERT_TRUE(wait_for(world, BASEMENT, RegionState::Active));
            log::flush();
            EXPECT_NE(m_sink.text.find("The scene has no region"), std::string::npos);
            EXPECT_EQ(world.request_region("kitchen"_sid, RegionState::Active, DOOR), StatusCode::NotFound);
            EXPECT_EQ(world.release_region("kitchen"_sid, DOOR), StatusCode::NotFound);
            EXPECT_EQ(world.request_region(ATTIC, RegionState::Loading, DOOR), StatusCode::InvalidArgument);
            EXPECT_EQ(world.get_region_state("kitchen"_sid), RegionState::Unloaded);
        }

        TEST_F(RegionTest, SystemsRequestRegions) {
            start();
            World& world               = create_ready();
            get_journal(world).request = [](const auto& send) {
                send({.region = BASEMENT, .requester = DOOR});
                send({.region = ATTIC, .requester = DOOR, .state = RegionState::Ready});
            };
            tick(world);
            ASSERT_TRUE(wait_for(world, BASEMENT, RegionState::Active));
            ASSERT_TRUE(wait_for(world, ATTIC, RegionState::Ready));
            get_journal(world).request = [](const auto& send) {
                send({.region = BASEMENT, .requester = DOOR, .state = RegionState::Unloaded});
            };
            tick(world);
            update();
            EXPECT_EQ(world.get_region_state(BASEMENT), RegionState::Unloaded);
        }

    } // namespace

} // namespace wmoge::world_test
