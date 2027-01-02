// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/ecs/world_run.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/simulation/rendering.hpp>
#include <wmoge/simulation/simulation_systems.hpp>
#include <wmoge/world/scene_data.generated.hpp>
#include <wmoge/world/world_systems.hpp>

#include <gtest/gtest.h>

#include <memory>

namespace wmoge::simulation {

    namespace {

        using ecs::Entity;

        /** @brief Blends the volumes of a small world. */
        class PostProcessTest : public ::testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(m_pages.initialize({
                    .page_size      = ecs::WORLD_PAGE_SIZE,
                    .page_alignment = ecs::MAX_ALIGNMENT,
                    .max_pages      = 256,
                }));
                world::register_types(m_types);
                simulation::register_types(m_types);
                constexpr ecs::SystemEntry FRAME[] = {{.name = "blend_post_process"}};
                auto definition                    = ecs::create_definition(m_types, {.name = "test", .frame = FRAME});
                ASSERT_TRUE(definition);
                m_definition.emplace(std::move(definition).value());
                m_world = std::make_unique<ecs::World>(
                    *m_definition,
                    ecs::WorldDesc{.allocator = m_pages, .max_entities = 64}
                );
                m_camera = m_world->create();
                m_world->add(m_camera, world::Transform{});
                m_world->add(m_camera, Camera{});
                m_world->get_data<ActiveCamera>().entity = m_camera;
            }

            Entity add_volume(const PostProcessVolume& volume, const wmoge::Transform& placement = {}) {
                const Entity entity = m_world->create();
                m_world->add(entity, world::Transform{.value = placement});
                m_world->add(entity, volume);
                return entity;
            }

            [[nodiscard]] const CameraLook& get_look(const Vec3& position = {}) {
                m_world->edit<world::Transform>(m_camera)->value.translation = position;
                ecs::run(*m_world, ecs::ListKind::Frame, {.delta_time = 0.1f});
                return m_world->get_data<CameraLook>();
            }

            /** @brief Return a box of four meters around the entity. */
            [[nodiscard]] static PostProcessVolume make_box(Flags<PostProcessFlags> overrides) {
                PostProcessVolume volume;
                volume.size      = {4.0f, 4.0f, 4.0f};
                volume.overrides = static_cast<PostProcessFlags>(overrides.bits());
                return volume;
            }

            [[nodiscard]] static schema::AssetRef<render::Texture> make_texture(u32 index) {
                return schema::AssetRef<render::Texture>(
                    asset::to_handle<render::Texture>({.bits = (u64{1} << 32) | index})
                );
            }

            SystemAllocator                m_allocator;
            PageAllocator                  m_pages;
            ecs::Registry                  m_types{m_allocator};
            Optional<ecs::WorldDefinition> m_definition;
            std::unique_ptr<ecs::World>    m_world;
            Entity                         m_camera;
        };

        TEST_F(PostProcessTest, MixesNumbersAtTheBorder) {
            PostProcessVolume volume      = make_box(PostProcessFlags::Exposure);
            volume.settings.exposure.ev   = 4.0f;
            volume.settings.vignette      = 1.0f;
            volume.settings.exposure.mode = render::ExposureMode::Automatic;
            static_cast<void>(add_volume(volume, {.translation = {10.0f, 0.0f, 0.0f}}));
            m_world->get_data<WorldLook>().post_process.exposure.ev = 8.0f;

            EXPECT_EQ(get_look({7.9f, 0.0f, 0.0f}).post_process.exposure.ev, 8.0f) << "Outside";
            EXPECT_FLOAT_EQ(get_look({8.25f, 0.0f, 0.0f}).post_process.exposure.ev, 7.0f);
            EXPECT_EQ(get_look({8.25f, 0.0f, 0.0f}).post_process.exposure.mode, render::ExposureMode::Fixed);
            EXPECT_FLOAT_EQ(get_look({8.75f, 0.0f, 0.0f}).post_process.exposure.ev, 5.0f);
            EXPECT_EQ(get_look({8.75f, 0.0f, 0.0f}).post_process.exposure.mode, render::ExposureMode::Automatic);
            EXPECT_EQ(get_look({10.0f, 0.5f, 0.0f}).post_process.exposure.ev, 4.0f);
            EXPECT_EQ(get_look({10.0f, 0.0f, 0.0f}).post_process.vignette, 0.0f) << "Not an overridden group";
        }

        TEST_F(PostProcessTest, FollowsTheBoxOfTheEntity) {
            PostProcessVolume volume = make_box(PostProcessFlags::Lens);
            volume.settings.vignette = 1.0f;
            volume.blend_distance    = 0.0f;
            const Quat turn          = math::from_axis_angle({0.0f, 0.0f, 1.0f}, 1.5707964f);
            static_cast<void>(add_volume(volume, {.rotation = turn, .scale = {3.0f, 1.0f, 1.0f}}));
            EXPECT_EQ(get_look({0.0f, 5.5f, 0.0f}).post_process.vignette, 1.0f);
            EXPECT_EQ(get_look({5.5f, 0.0f, 0.0f}).post_process.vignette, 0.0f);
            EXPECT_EQ(get_look({1.5f, 0.0f, 0.0f}).post_process.vignette, 1.0f);
        }

        TEST_F(PostProcessTest, AppliesVolumesByPriority) {
            PostProcessVolume room = make_box(PostProcessFlags::Lens);
            room.priority          = 2;
            room.settings.vignette = 0.5f;
            static_cast<void>(add_volume(room));
            PostProcessVolume world =
                make_box(Flags<PostProcessFlags>(PostProcessFlags::Lens) | PostProcessFlags::Bloom);
            world.is_global               = true;
            world.priority                = 1;
            world.settings.vignette       = 0.25f;
            world.settings.bloom.strength = 0.5f;
            static_cast<void>(add_volume(world));
            EXPECT_EQ(get_look().post_process.vignette, 0.5f);
            EXPECT_EQ(get_look().post_process.bloom.strength, 0.5f);
            EXPECT_EQ(get_look({100.0f, 0.0f, 0.0f}).post_process.vignette, 0.25f);
            EXPECT_FLOAT_EQ(get_look({1.5f, 0.0f, 0.0f}).post_process.vignette, 0.375f);
        }

        TEST_F(PostProcessTest, OpensTheApertureSlowly) {
            PostProcessVolume volume                      = make_box(PostProcessFlags::DepthOfField);
            volume.settings.depth_of_field.enabled        = true;
            volume.settings.depth_of_field.focus_distance = 2.0f;
            volume.settings.depth_of_field.f_stop         = 2.0f;
            static_cast<void>(add_volume(volume));
            EXPECT_FALSE(get_look({3.0f, 0.0f, 0.0f}).post_process.depth_of_field.enabled);
            const render::DepthOfField border = get_look({1.75f, 0.0f, 0.0f}).post_process.depth_of_field;
            EXPECT_TRUE(border.enabled);
            EXPECT_EQ(border.focus_distance, 2.0f);
            EXPECT_FLOAT_EQ(border.f_stop, 8.0f);
            EXPECT_FLOAT_EQ(get_look().post_process.depth_of_field.f_stop, 2.0f);
        }

        TEST_F(PostProcessTest, MixesTwoColorTables) {
            m_world->get_data<WorldLook>().post_process.tone_mapping.color_table = make_texture(1);
            PostProcessVolume volume                 = make_box(PostProcessFlags::ToneMapping);
            volume.settings.tone_mapping.color_table = make_texture(2);
            static_cast<void>(add_volume(volume));
            CameraLook look = get_look({1.75f, 0.0f, 0.0f});
            EXPECT_EQ(look.post_process.tone_mapping.color_table.handle(), make_texture(1).handle());
            EXPECT_EQ(look.color_table_blend.table, make_texture(2).handle());
            EXPECT_FLOAT_EQ(look.color_table_blend.weight, 0.25f);
            look = get_look();
            EXPECT_EQ(look.post_process.tone_mapping.color_table.handle(), make_texture(2).handle());
            EXPECT_EQ(look.color_table_blend.weight, 0.0f);

            // The third table replaces the weaker of the first two.
            volume.priority                          = 1;
            volume.settings.tone_mapping.color_table = make_texture(3);
            volume.blend_distance                    = 2.0f;
            static_cast<void>(add_volume(volume));
            look = get_look({1.25f, 0.0f, 0.0f});
            EXPECT_EQ(look.post_process.tone_mapping.color_table.handle(), make_texture(2).handle());
            EXPECT_EQ(look.color_table_blend.table, make_texture(3).handle());
            EXPECT_FLOAT_EQ(look.color_table_blend.weight, 0.375f);
        }

    } // namespace
} // namespace wmoge::simulation
