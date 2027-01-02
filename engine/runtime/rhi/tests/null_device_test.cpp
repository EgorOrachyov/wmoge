// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/null_device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi/uploader.hpp>
#include <wmoge/rhi/validation.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>

namespace wmoge::rhi::test {
    namespace {

        class SilentSink final : public LogSink {
        public:
            void write(const LogMessage&) noexcept override {}
        };

        class NullDeviceTest : public ::testing::Test {
        protected:
            void SetUp() override { initialize(0); }

            void initialize(u64 lost_submission) {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                ASSERT_TRUE(m_queue.initialize({.allocator = m_allocator, .capacity = 4}));
                ASSERT_TRUE(m_registry.initialize({}));
                NullDeviceDesc desc;
                desc.device.recording_slot_count = 1;
                desc.device.max_command_buffers  = 2;
                desc.device.max_notifications    = 1;
                desc.device.frame_data_size      = 4096;
                desc.device.limits               = {3, 8, 8, 8, 8, 8, 8, 8, 1};
                desc.lost_submission             = lost_submission;
                register_null_device(m_registry, desc);
                register_uploader(m_registry, {.staging_size = 256, .max_uploads = 1});
                m_registry.require<Device>();
                m_registry.require<Uploader>();
                ASSERT_TRUE(m_container.construct(m_registry));
                ASSERT_TRUE(m_lifecycle.initialize(m_registry, m_container));
                m_device = &m_container.get<Device>();
            }

            void TearDown() override {
                m_lifecycle.shutdown();
                log::shutdown();
            }

            SystemAllocator      m_allocator;
            SilentSink           m_sink;
            CompletionQueue      m_queue;
            di::ServiceRegistry  m_registry{m_allocator};
            di::ServiceContainer m_container{m_allocator};
            di::ServiceLifecycle m_lifecycle{m_allocator};
            Device*              m_device = nullptr;
            const BufferDesc     m_buffer{.size = 256, .usage = BufferUsage::CopyDestination | BufferUsage::Index};
        };

        TEST(RhiValidation, ResolvesRemainingMipsAndLayersFromBase) {
            const TextureDesc texture{.mip_count = 5, .layer_count = 6};
            TextureRange      range{.base_mip = 2, .base_layer = 5};
            ASSERT_TRUE(is_valid_range(range, texture));
            const TextureRange resolved = resolve(range, texture);
            EXPECT_EQ(resolved.mip_count, 3u);
            EXPECT_EQ(resolved.layer_count, 1u);
            range.layer_count = 2;
            EXPECT_FALSE(is_valid_range(range, texture));
            range.layer_count = 1;
            range.base_mip    = 5;
            EXPECT_FALSE(is_valid_range(range, texture));
        }

        TEST_F(NullDeviceTest, RetiresBuffersUntilIdle) {
            EXPECT_EQ(m_device->create_buffer({}).status(), StatusCode::InvalidArgument);
            // Frame data and staging occupy two of the three slots.
            const auto first = m_device->create_buffer(m_buffer);
            ASSERT_TRUE(first);
            EXPECT_EQ(m_device->create_buffer(m_buffer).status(), StatusCode::OutOfCapacity);
            m_device->destroy(first.value());
            EXPECT_EQ(m_device->create_buffer(m_buffer).status(), StatusCode::OutOfCapacity);
            ASSERT_TRUE(m_device->wait_idle());
            const auto next = m_device->create_buffer(m_buffer);
            ASSERT_TRUE(next);
            EXPECT_NE(next.value(), first.value());
            m_device->destroy(next.value());
        }

        TEST_F(NullDeviceTest, CountsOnlySubmittedCommandsAndDeliversNotificationOnce) {
            const auto buffer = m_device->create_buffer(m_buffer);
            ASSERT_TRUE(buffer);
            ASSERT_TRUE(m_device->begin_frame());
            auto& discarded = m_device->acquire_command_buffer(QueueType::Graphics, 0);
            discarded.fill_buffer(buffer.value(), 0, 256, 1);
            discarded.close();
            m_device->discard(discarded);
            auto& commands = m_device->acquire_command_buffer(QueueType::Graphics, 0);
            commands.fill_buffer(buffer.value(), 0, 256, 2);
            commands.close();
            CommandBuffer* const list[] = {&commands};
            const auto           point  = m_device->submit({.command_buffers = list});
            m_device->end_frame();
            m_device->destroy(buffer.value());
            ASSERT_TRUE(point);
            EXPECT_TRUE(m_device->is_complete(point.value()));
#if WG_ENABLE_STATS
            const auto stats = m_device->get_stats();
            EXPECT_EQ(stats.submissions, 1u);
            EXPECT_EQ(stats.command_buffers, 1u);
            EXPECT_EQ(stats.commands.copies, 1u);
#endif
            ASSERT_TRUE(m_device->notify(point.value(), m_queue, 42));
            EXPECT_EQ(m_device->notify(point.value(), m_queue, 43), StatusCode::OutOfCapacity);
            ASSERT_TRUE(m_device->wait_idle());
            Completion results[2];
            ASSERT_EQ(m_queue.poll(results), 1u);
            EXPECT_TRUE(results[0].status);
            EXPECT_EQ(results[0].point, point.value());
            EXPECT_EQ(results[0].user_data, 42u);
        }

#if WG_ENABLE_ASSERTS && GTEST_HAS_DEATH_TEST
        TEST_F(NullDeviceTest, RejectsSubmissionBeforeClose) {
            ASSERT_TRUE(m_device->begin_frame());
            auto&                commands = m_device->acquire_command_buffer(QueueType::Graphics, 0);
            CommandBuffer* const list[]   = {&commands};
            EXPECT_EXIT(
                static_cast<void>(m_device->submit({.command_buffers = list})),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
            commands.close();
            m_device->discard(commands);
            m_device->end_frame();
        }
#endif

        class DeviceLossTest : public NullDeviceTest {
        protected:
            void SetUp() override { initialize(2); }
        };

        TEST_F(DeviceLossTest, ReportsDeviceLossToPendingNotifications) {
            ASSERT_TRUE(m_device->begin_frame());
            const auto first = m_device->submit({});
            EXPECT_TRUE(first);
            if (first) {
                EXPECT_TRUE(m_device->notify(first.value(), m_queue, 7));
            }
            EXPECT_EQ(m_device->submit({}).status(), StatusCode::DeviceLost);
            m_device->end_frame();
            EXPECT_TRUE(m_device->is_lost());
            EXPECT_EQ(m_device->create_buffer(m_buffer).status(), StatusCode::DeviceLost);
            Completion results[1];
            ASSERT_EQ(m_queue.poll(results), 1u);
            EXPECT_EQ(results[0].status, StatusCode::DeviceLost);
            EXPECT_EQ(results[0].user_data, 7u);
        }

        TEST_F(NullDeviceTest, PublishesUploadAndReleasesStaging) {
            auto&      uploader = m_container.get<Uploader>();
            const auto buffer   = m_device->create_buffer(m_buffer);
            ASSERT_TRUE(buffer);
            const auto block = uploader.reserve(256);
            ASSERT_TRUE(block);
            std::ranges::fill(block.value().data, byte{0x42});
            EXPECT_EQ(uploader.reserve(1).status(), StatusCode::OutOfCapacity);
            ASSERT_TRUE(uploader.submit(
                BufferUploadDesc{
                    .block       = block.value().handle,
                    .destination = buffer.value(),
                    .size        = 256,
                    .final_state = ResourceState::IndexBuffer,
                    .queue       = &m_queue,
                    .user_data   = 19
                }
            ));
            ASSERT_TRUE(m_device->begin_frame());
            EXPECT_TRUE(uploader.flush(0));
            Completion results[1];
            EXPECT_EQ(m_queue.poll(results), 0u);
            auto& commands = m_device->acquire_command_buffer(QueueType::Graphics, 0);
            uploader.publish(commands);
            commands.close();
            CommandBuffer* const list[] = {&commands};
            EXPECT_TRUE(m_device->submit({.command_buffers = list}));
            m_device->end_frame();
            m_device->destroy(buffer.value());
            ASSERT_EQ(m_queue.poll(results), 1u);
            EXPECT_TRUE(results[0].status);
            EXPECT_EQ(results[0].user_data, 19u);
            EXPECT_EQ(results[0].point.queue, QueueType::Transfer);
#if WG_ENABLE_STATS
            EXPECT_EQ(uploader.get_stats().uploaded_bytes, 256u);
            EXPECT_EQ(uploader.get_stats().block_count, 0u);
#endif
            const auto reused = uploader.reserve(256);
            ASSERT_TRUE(reused);
            uploader.cancel(reused.value().handle);
        }

    } // namespace
} // namespace wmoge::rhi::test
