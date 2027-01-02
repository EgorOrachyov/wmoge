// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/simulation/rendering.hpp>

#include <gtest/gtest.h>

namespace wmoge::simulation {
    namespace {

        TEST(EnvironmentTest, MixesNumbersAndReplacesTheRest) {
            render::Environment first;
            render::Environment second;
            first.ambient_intensity   = 100.0f;
            second.ambient_intensity  = 300.0f;
            second.sky.mode           = render::SkyMode::Atmosphere;
            second.sky.haze_density   = 5.0f;
            first.height_fog.density  = 0.2f;
            second.height_fog.density = 0.4f;
            second.wind.direction     = {0.0f, 0.0f, 1.0f};
            second.wind.speed         = 8.0f;

            const render::Environment early = mix_environments(first, second, 0.25f);
            EXPECT_FLOAT_EQ(early.ambient_intensity, 150.0f);
            EXPECT_EQ(early.sky.mode, render::SkyMode::None);
            EXPECT_FLOAT_EQ(early.sky.haze_density, 2.0f);
            EXPECT_FLOAT_EQ(early.height_fog.density, 0.25f);
            EXPECT_FLOAT_EQ(early.wind.speed, 2.0f);
            EXPECT_NEAR(math::length(early.wind.direction), 1.0f, 1e-5f);
            EXPECT_EQ(mix_environments(first, second, 0.5f).sky.mode, render::SkyMode::Atmosphere);
            EXPECT_EQ(mix_environments(first, second, 1.0f).sky, second.sky);
            EXPECT_EQ(mix_environments(first, second, 0.0f).wind, first.wind);
        }

        TEST(EnvironmentTest, NewCloudsKeepTheirShape) {
            render::Environment clear;
            render::Environment storm;
            storm.clouds            = {.coverage = 0.8f, .density = 0.1f, .base_height = 600.0f, .thickness = 4000.0f};
            render::Environment mix = mix_environments(clear, storm, 0.25f);
            EXPECT_FLOAT_EQ(mix.clouds.coverage, 0.2f);
            EXPECT_EQ(mix.clouds.base_height, 600.0f);
            EXPECT_EQ(mix.clouds.thickness, 4000.0f);
            mix = mix_environments(storm, clear, 0.75f);
            EXPECT_FLOAT_EQ(mix.clouds.coverage, 0.2f);
            EXPECT_EQ(mix.clouds.base_height, 600.0f);
        }

    } // namespace
} // namespace wmoge::simulation
