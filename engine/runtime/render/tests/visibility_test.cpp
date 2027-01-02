// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/core/config.hpp>

// The reference on the CPU is a debug tool.
#if WG_ENABLE_NON_RETAIL

    #include <cmath>
    #include <random>

namespace wmoge::render::test {
    namespace {

        class VisibilityTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_renderer  = m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
                m_reference = m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
                m_cube      = create_mesh(make_cube());
                m_scene->get_write_packet().set_sun({.direction = math::normalize(Vec3(-0.5f, -1.0f, -0.7f))});
                m_scene->get_write_packet().set_environment({.ambient_intensity = 0.3f});
            }

            /** @brief Render a frame with both ways of culling. Return the number of different pixels. */
            [[nodiscard]] u32 compare(const char* name) {
                const Image image                       = render(m_renderer);
                m_system->get_debug_view().culls_on_cpu = true;
                const Image reference                   = render(m_reference);
                m_system->get_debug_view().culls_on_cpu = false;

                u32 count = 0;
                for (usize i = 0; i < image.pixels.size(); ++i) {
                    const Image::Pixel& a = image.pixels[i];
                    const Image::Pixel& b = reference.pixels[i];
                    count += a.r != b.r || a.g != b.g || a.b != b.b ? 1 : 0;
                }

                if (count > 0) {
                    image.save(name);
                    reference.save((std::string(name) + "_reference").c_str());
                }

                return count;
            }

            /** @brief Return the counters of the last frame, which arrive a few frames later. */
            [[nodiscard]] VisibilityCounters get_counters() {
                for (u32 i = 0; i < 5; ++i) {
                    static_cast<void>(render(m_renderer));
                }

                return m_system->get_visibility();
            }

            Handle<MaterialInstance> create_color(const Color& color, EngineMaterialDesc desc = {}) {
                return create_material(desc, {.base_color = color});
            }

            RendererHandle m_renderer;
            RendererHandle m_reference;
            Handle<Mesh>   m_cube;
        };

        [[nodiscard]] Affine3 make_place(const Vec3& position, const Vec3& scale, f32 angle = 0.0f) {
            return math::to_affine({
                .translation = position,
                .rotation    = math::from_axis_angle(math::normalize(Vec3(0.3f, 1.0f, 0.2f)), angle),
                .scale       = scale,
            });
        }

        TEST_F(VisibilityTest, MatchesTheReferenceWhileEverythingMoves) {
            std::mt19937                          random(7);
            std::uniform_real_distribution<f32>   unit(-1.0f, 1.0f);
            const Handle<Mesh>                    sphere = create_mesh(make_sphere());
            std::vector<Handle<MaterialInstance>> materials;
            for (u32 i = 0; i < 12; ++i) {
                const BlendMode blend   = i % 4 == 3 ? BlendMode::Transparent : BlendMode::Opaque;
                const auto      channel = [&] { return unit(random) * 0.4f + 0.6f; };
                materials.push_back(
                    create_color({channel(), channel(), channel(), 0.5f}, {.blend = blend, .two_sided = i % 3 == 0})
                );
            }

            struct Object {
                InstanceHandle handle;
                Vec3           position;
                Vec3           velocity;
                Vec3           scale;
            };

            std::vector<Object> objects;
            for (u32 i = 0; i < 1500; ++i) {
                const f32 size = i < 20 ? 1.5f : 0.15f + 0.1f * unit(random);
                Object    object{
                    .position = Vec3(unit(random), unit(random), unit(random)) * 9.0f,
                    .velocity = Vec3(unit(random), unit(random), unit(random)) * 0.6f,
                    .scale    = Vec3(size, size * (1.3f + unit(random)), size),
                };
                object.handle =
                    add(i % 2 == 0 ? m_cube : sphere,
                        materials[i % materials.size()],
                        make_place(object.position, object.scale));
                objects.push_back(object);
            }

            for (u32 frame = 0; frame < 24; ++frame) {
                const f32 angle            = static_cast<f32>(frame) * (frame < 12 ? 0.05f : 0.9f);
                m_camera.world_from_camera = math::to_affine({
                    .translation = {std::sin(angle) * 7.0f, 0.5f, std::cos(angle) * 7.0f},
                    .rotation    = math::from_axis_angle({0.0f, 1.0f, 0.0f}, angle),
                });
                for (usize i = 0; i < objects.size(); i += 2) {
                    Object& object = objects[i];
                    object.position += object.velocity;
                    ASSERT_TRUE(m_scene->get_write_packet().get_writer().set_transform(
                        object.handle,
                        make_place(object.position, object.scale, angle)
                    ));
                }

                ASSERT_EQ(compare("visibility_moving"), 0u) << "Frame " << frame;
            }

            const VisibilityCounters counters = get_counters();
            EXPECT_GT(counters.visible_instances, 50u);
            EXPECT_GT(counters.hidden_instances, 20u);
            EXPECT_LE(counters.draw_commands, 2 * materials.size());
        }

        TEST_F(VisibilityTest, HidesObjectsBehindAWallUntilItMoves) {
            const InstanceHandle wall =
                add(m_cube, create_color({0.5f, 0.5f, 0.5f}), make_place({}, {4.0f, 4.0f, 0.1f}));
            const auto red = create_color({1.0f, 0.0f, 0.0f});
            for (u32 i = 0; i < 100; ++i) {
                const auto x = static_cast<f32>(i % 10) * 0.4f - 1.8f;
                const auto y = static_cast<f32>(i / 10) * 0.4f - 1.8f;
                add(m_cube, red, make_place({x, y, -2.0f}, {0.1f, 0.1f, 0.1f}));
            }

            VisibilityCounters counters = get_counters();
            EXPECT_EQ(counters.visible_instances, 1u);
            EXPECT_EQ(counters.hidden_instances, 100u);
            EXPECT_EQ(counters.draw_commands, 1u);
            EXPECT_EQ(counters.triangles, 12u);

            // The door opens in one frame, and nothing may appear late.
            ASSERT_TRUE(m_scene->get_write_packet().get_writer().set_transform(
                wall,
                make_place({7.0f, 0.0f, 0.0f}, {4.0f, 4.0f, 0.1f})
            ));
            EXPECT_EQ(compare("visibility_door"), 0u);
            counters = get_counters();
            EXPECT_EQ(counters.hidden_instances, 0u);
            EXPECT_EQ(counters.draw_commands, 2u);
            EXPECT_EQ(counters.triangles, 12u * counters.visible_instances);

            // A cut to the other side of the closed door.
            ASSERT_TRUE(
                m_scene->get_write_packet().get_writer().set_transform(wall, make_place({}, {4.0f, 4.0f, 0.1f}))
            );
            static_cast<void>(render(m_renderer));
            m_camera.world_from_camera = math::to_affine({
                .translation = {0.0f, 0.0f, -6.0f},
                .rotation    = math::from_axis_angle({0.0f, 1.0f, 0.0f}, 3.1415927f),
            });
            EXPECT_EQ(compare("visibility_cut"), 0u);
        }

        TEST_F(VisibilityTest, SkipsTransparentObjectsBehindOthers) {
            add(m_cube, create_color({0.5f, 0.5f, 0.5f}), make_place({}, {1.0f, 4.0f, 0.1f}));
            const auto glass = create_color({0.0f, 1.0f, 0.0f, 0.5f}, {.blend = BlendMode::Transparent});
            for (i32 i = -3; i <= 3; ++i) {
                add(m_cube, glass, make_place({static_cast<f32>(i) * 0.7f, 0.0f, -1.0f}, {0.2f, 0.2f, 0.2f}));
            }

            static_cast<void>(render(m_renderer));
            EXPECT_EQ(compare("visibility_transparent"), 0u);
            EXPECT_EQ(compare("visibility_transparent"), 0u);
        }

        TEST_F(VisibilityTest, FreezesTheViewForCulling) {
            const auto red = create_color({1.0f, 0.0f, 0.0f});
            add(m_cube, create_color({0.5f, 0.5f, 0.5f}), make_place({}, {1.0f, 1.0f, 0.1f}));
            add(m_cube, red, make_place({0.0f, 0.0f, -2.0f}, {0.2f, 0.2f, 0.2f}));
            static_cast<void>(render(m_renderer));
            static_cast<void>(render(m_renderer));
            m_system->get_debug_view().is_culling_frozen = true;
            static_cast<void>(render(m_renderer));

            // From the side, the hidden cube is missing until culling follows the camera again.
            m_camera.world_from_camera = math::to_affine({
                .translation = {5.0f, 0.0f, -2.0f},
                .rotation    = math::from_axis_angle({0.0f, 1.0f, 0.0f}, 1.5707963f),
            });
            const Image frozen         = render(m_renderer);
            EXPECT_EQ(frozen.get(SIZE / 2, SIZE / 2).r, frozen.get(SIZE / 2, SIZE / 2).b);
            m_system->get_debug_view().is_culling_frozen = false;
            const Image thawed                           = render(m_renderer);
            EXPECT_GT(thawed.get(SIZE / 2, SIZE / 2).r, thawed.get(SIZE / 2, SIZE / 2).b + 20);
        }

        class SmallListTest : public VisibilityTest {
        protected:
            RenderSystemDesc get_system_desc() const override {
                RenderSystemDesc desc           = ImageTest::get_system_desc();
                desc.settings.max_visible_draws = 64;
                return desc;
            }
        };

        TEST_F(SmallListTest, FullListSkipsObjectsAndWarnsOnce) {
            const auto material = create_color({1.0f, 1.0f, 1.0f});
            for (u32 i = 0; i < 100; ++i) {
                const auto x = static_cast<f32>(i % 10) * 0.4f - 1.8f;
                const auto y = static_cast<f32>(i / 10) * 0.4f - 1.8f;
                add(m_cube, material, make_place({x, y, 0.0f}, {0.1f, 0.1f, 0.1f}));
            }

            EXPECT_EQ(get_counters().visible_instances, 64u);
            log::flush();
            EXPECT_EQ(m_sink.count, 1u);
            static_cast<void>(get_counters());
            log::flush();
            EXPECT_EQ(m_sink.count, 1u);
            m_sink.count = 0;
        }

    } // namespace
} // namespace wmoge::render::test

#endif
