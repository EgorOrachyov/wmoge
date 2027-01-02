// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../src/scene/sky_light_internal.hpp"

#include <wmoge/math/vec.hpp>

#include <gtest/gtest.h>

#include <cmath>

namespace wmoge::render::detail {
    namespace {

        [[nodiscard]] SkyLight get_light(SkyModel& model, const Environment& environment, f32 sun_height) {
            model.update(
                environment,
                {.direction = {std::sqrt(1.0f - sun_height * sun_height), -sun_height, 0.0f}, .intensity = 100'000.0f}
            );
            return model.get_light();
        }

        TEST(SkyLightTest, TheSunGetsRedAtTheHorizon) {
            SkyModel    model;
            Environment environment;
            environment.sky.mode = SkyMode::Atmosphere;
            const SkyLight noon  = get_light(model, environment, 1.0f);
            EXPECT_GT(noon.sun_at_ground.z, 70'000.0f);
            EXPECT_LT(noon.sun_at_ground.x, 100'000.0f);
            EXPECT_GT(noon.sun_at_clouds.z, noon.sun_at_ground.z) << "Less air above the clouds";

            const SkyLight evening = get_light(model, environment, 0.03f);
            EXPECT_GT(evening.sun_at_ground.x, evening.sun_at_ground.z * 5.0f);
            EXPECT_LT(evening.sun_at_ground.x, noon.sun_at_ground.x * 0.7f);
            EXPECT_EQ(get_light(model, environment, -0.05f).sun_at_ground, Vec3());
        }

        TEST(SkyLightTest, TheSkyIsBlueAndFadesAfterSunset) {
            SkyModel    model;
            Environment environment;
            environment.sky.mode = SkyMode::Atmosphere;

            // A clear sky at noon has some thousand nits.
            const Vec3 noon = get_light(model, environment, 0.8f).ambient_above;
            EXPECT_GT(noon.z, noon.x * 1.5f);
            EXPECT_GT(noon.y, 1'500.0f);
            EXPECT_LT(noon.y, 9'000.0f);

            f32 last = noon.y;
            for (const f32 height : {0.3f, 0.05f, -0.05f, -0.15f, -0.3f}) {
                const Vec3 light = get_light(model, environment, height).ambient_above;
                EXPECT_LT(light.y, last) << height;
                EXPECT_GE(light.y, 0.0f);
                last = light.y;
            }

            EXPECT_LT(last, 1.0f) << "Night";
        }

        TEST(SkyLightTest, MoreAirChangesTheLight) {
            SkyModel    model;
            Environment environment;
            environment.sky.mode         = SkyMode::Atmosphere;
            const SkyLight clear         = get_light(model, environment, 0.5f);
            environment.sky.haze_density = 11.0f;

            // The haze has a height of 1.2 km, and the way through it is twice as long.
            const f32 expected = std::exp(-10.0f * 4.44e-3f * 1.2f * 2.0f);
            const f32 hazy     = get_light(model, environment, 0.5f).sun_at_ground.y;
            EXPECT_NEAR(hazy / clear.sun_at_ground.y, expected, 0.01f);
            environment.sky.air_density   = 0.0f;
            environment.sky.haze_density  = 0.0f;
            environment.sky.ozone_density = 0.0f;
            const SkyLight space          = get_light(model, environment, 0.5f);
            EXPECT_NEAR(space.sun_at_ground.y, 100'000.0f, 1.0f);
            EXPECT_EQ(space.ambient_above, Vec3());
        }

        TEST(SkyLightTest, OtherSkiesKeepTheSun) {
            SkyModel    model;
            Environment environment;
            environment.ambient_intensity = 50.0f;
            EXPECT_EQ(get_light(model, environment, 0.02f).sun_at_ground, Vec3(100'000.0f));
            EXPECT_EQ(get_light(model, environment, 0.5f).ambient_above, Vec3(50.0f));
            environment.sky = {.mode = SkyMode::Color, .color = {1.0f, 0.5f, 0.0f}, .intensity = 10.0f};
            EXPECT_EQ(get_light(model, environment, 0.5f).ambient_above, Vec3(10.0f, 5.0f, 0.0f));
        }

        TEST(SkyLightTest, TheGroundReturnsAPartOfTheLight) {
            SkyModel    model;
            Environment environment;
            environment.ambient_intensity = 50.0f;
            EXPECT_EQ(get_light(model, environment, 0.5f).ambient_below, Vec3(50.0f)) << "Even light without a sky";
            environment.sky = {.mode = SkyMode::Color, .intensity = 10.0f, .ground_color = {0.5f, 0.2f, 0.0f}};
            EXPECT_EQ(get_light(model, environment, 0.5f).ambient_below, Vec3(5.0f, 2.0f, 0.0f));
            environment.sky.mode = SkyMode::Texture;
            EXPECT_EQ(get_light(model, environment, 0.5f).ambient_below, Vec3(25.0f, 10.0f, 0.0f));

            // The ground of an atmosphere also gets the sun, unless clouds cover it.
            environment.sky.mode         = SkyMode::Atmosphere;
            environment.sky.ground_color = {0.3f, 0.3f, 0.3f};
            const SkyLight clear         = get_light(model, environment, 0.8f);
            const f32      expected      = (clear.sun_at_ground.y * 0.8f / 3.14159f + clear.ambient_above.y) * 0.3f;
            EXPECT_NEAR(clear.ambient_below.y, expected, expected * 1e-3f);
            environment.clouds.coverage = 1.0f;
            const SkyLight covered      = get_light(model, environment, 0.8f);
            EXPECT_NEAR(covered.ambient_below.y, covered.ambient_above.y * 0.3f, 1.0f);
        }

        TEST(SkyLightTest, CloudsSpreadTheLight) {
            SkyModel    model;
            Environment environment;
            environment.sky.mode        = SkyMode::Atmosphere;
            const Vec3 clear            = get_light(model, environment, 0.8f).ambient_above;
            environment.clouds.coverage = 1.0f;
            const Vec3 covered          = get_light(model, environment, 0.8f).ambient_above;
            EXPECT_LT(covered.z / covered.x, clear.z / clear.x) << "Clouds are gray";
            environment.clouds.density = 0.4f;
            EXPECT_LT(get_light(model, environment, 0.8f).ambient_above.y, covered.y * 0.4f) << "Dark clouds";
        }

    } // namespace
} // namespace wmoge::render::detail
