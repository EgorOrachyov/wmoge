// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "event_queue_internal.hpp"
#include "gamepad_internal.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/core/containers/fixed_pool.hpp>
#include <wmoge/core/memory/system_allocator.hpp>

#include <gtest/gtest.h>

namespace wmoge::platform {
    namespace {

        class PlatformEventQueue : public ::testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(queue.initialize(8, 16));
                first  = windows.emplace(0);
                second = windows.emplace(0);
            }

            void push_key(WindowHandle window, Key key) {
                Event event = make_event(EventType::KeyPressed, window, {});
                event.key   = {key, {}};
                queue.push(event);
            }

            void push_motion(WindowHandle window, f32 x, EventType type = EventType::MouseMoved) {
                Event event  = make_event(type, window, TimePoint{Duration{++time}});
                event.motion = {x, 2.0f * x, 1.0f, 2.0f};
                queue.push(event);
            }

            SystemAllocator           allocator;
            EventQueue                queue{allocator};
            FixedPool<int, 2, Window> windows;
            WindowHandle              first;
            WindowHandle              second;
            i64                       time = 0;
        };

        TEST_F(PlatformEventQueue, KeepsMovementSeparateWhileSpaceRemains) {
            push_motion(first, 1.0f);
            push_motion(first, 2.0f);
            EXPECT_EQ(queue.publish().size(), 2);
            EXPECT_TRUE(queue.publish().empty());
        }

        TEST_F(PlatformEventQueue, MergesAdjacentMovementNearCapacity) {
            for (int i = 0; i < 5; ++i) {
                push_key(first, Key::A);
            }

            push_motion(first, 1.0f);
            push_motion(first, 2.0f);
            push_motion(first, 3.0f);
            const auto events = queue.publish();
            ASSERT_EQ(events.size(), 6);
            EXPECT_EQ(events[5].motion.x, 3.0f);
            EXPECT_EQ(events[5].motion.y, 6.0f);
            EXPECT_EQ(events[5].motion.delta_x, 3.0f);
            EXPECT_EQ(events[5].motion.delta_y, 6.0f);
            EXPECT_EQ(events[5].time, TimePoint{Duration{3}});
        }

        TEST_F(PlatformEventQueue, NeverMergesAcrossOtherEvents) {
            for (int i = 0; i < 4; ++i) {
                push_key(first, Key::A);
            }

            push_motion(first, 1.0f);
            push_key(first, Key::B);
            push_motion(first, 2.0f);
            push_motion(second, 3.0f);
            const auto events = queue.publish();
            ASSERT_EQ(events.size(), 8);
            EXPECT_EQ(events[4].motion.x, 1.0f);
            EXPECT_EQ(events[5].key.key, Key::B);
            EXPECT_EQ(events[6].motion.x, 2.0f);
            EXPECT_EQ(events[7].window, second);

            for (int i = 0; i < 6; ++i) {
                push_key(first, Key::A);
            }

            push_motion(first, 1.0f, EventType::MouseMoved);
            push_motion(first, 2.0f, EventType::MouseRawMoved);
            EXPECT_EQ(queue.publish().size(), 8);
        }

        TEST_F(PlatformEventQueue, EndsOverflowWithEventsLost) {
            for (int i = 0; i < 9; ++i) {
                push_key(first, Key::A);
            }

            push_motion(first, 1.0f);
            EXPECT_TRUE(queue.has_lost());
            const auto events = queue.publish();
            ASSERT_EQ(events.size(), 9);
            EXPECT_EQ(events[7].type, EventType::KeyPressed);
            EXPECT_EQ(events[8].type, EventType::EventsLost);

            push_key(first, Key::B);
            const auto next = queue.publish();
            ASSERT_EQ(next.size(), 1);
            EXPECT_EQ(next[0].type, EventType::KeyPressed);
        }

        TEST_F(PlatformEventQueue, CopiesDroppedPathsAndLosesOversizedText) {
            char path[] = "C:\\folder";
            queue.push_file_drop(first, {}, path);
            path[0] = 'X';
            queue.push_file_drop(first, {}, "too_long");
            push_key(first, Key::A);
            const auto events = queue.publish();
            ASSERT_EQ(events.size(), 2);
            EXPECT_EQ(events[0].path, WG_PLATFORM_WINDOWS ? "C:/folder" : "C:\\folder");
            EXPECT_EQ(events[1].type, EventType::EventsLost);
        }

        TEST_F(PlatformEventQueue, KeepsPublishedEventsWhileCollecting) {
            push_key(first, Key::A);
            const auto events = queue.publish();
            push_key(first, Key::B);
            push_key(second, Key::C);
            queue.discard(first);
            ASSERT_EQ(events.size(), 1);
            EXPECT_EQ(events[0].key.key, Key::A);

            const auto next = queue.publish();
            ASSERT_EQ(next.size(), 1);
            EXPECT_EQ(next[0].key.key, Key::C);
        }

        TEST_F(PlatformEventQueue, NamesEveryKey) {
            for (u8 i = 0; i < static_cast<u8>(Key::Count); ++i) {
                EXPECT_EQ(to_string(static_cast<Key>(i)) == "Unknown", i == 0);
            }
        }

        TEST(PlatformGamepad, FindsTheBrand) {
            EXPECT_EQ(get_gamepad_brand("78696e70757401000000000000000000"), GamepadBrand::Xbox);
            EXPECT_EQ(get_gamepad_brand("030000005e040000e002000000000000"), GamepadBrand::Xbox);
            EXPECT_EQ(get_gamepad_brand("030000004c050000e60c000000000000"), GamepadBrand::PlayStation);
            EXPECT_EQ(get_gamepad_brand("030000007e0500000920000000000000"), GamepadBrand::Nintendo);
            EXPECT_EQ(get_gamepad_brand("030000006d0400001dc2000000000000"), GamepadBrand::Generic);
            EXPECT_EQ(get_gamepad_brand(""), GamepadBrand::Generic);
        }

    } // namespace
} // namespace wmoge::platform
