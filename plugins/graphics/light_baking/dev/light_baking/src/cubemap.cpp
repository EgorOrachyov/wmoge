// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "cubemap_internal.hpp"

#include <wmoge/math/vec.hpp>

#include <algorithm>
#include <bit>
#include <cmath>

namespace wmoge::light_baking::detail {

    namespace {

        constexpr f32 PI               = 3.14159265f;
        constexpr u32 SAMPLES          = 128;
        constexpr u32 SMALLEST_MIP     = 4;
        constexpr f32 MIN_COLOR_WEIGHT = 0.01f; ///< Of the brightness. Keeps the noise of missing colors small.

        [[nodiscard]] f32 get_luminance(const Vec3& color) noexcept {
            return math::dot(color, Vec3(0.2126f, 0.7152f, 0.0722f));
        }

        /** @brief Return the size of a pixel as seen from the center, up to a factor. */
        [[nodiscard]] f32 get_solid_angle(f32 x, f32 y) noexcept {
            const f32 distance = 1.0f + x * x + y * y;
            return 1.0f / (distance * std::sqrt(distance));
        }

        [[nodiscard]] Vec3 sample(const Cubemap& cubemap, const Vec3& direction) noexcept {
            const Vec3 size(std::abs(direction.x), std::abs(direction.y), std::abs(direction.z));
            u32        face = 0;
            Vec2       place;
            if (size.x >= size.y && size.x >= size.z) {
                face  = direction.x > 0.0f ? 0 : 1;
                place = Vec2(direction.x > 0.0f ? -direction.z : direction.z, -direction.y) * (1.0f / size.x);
            } else if (size.y >= size.z) {
                face  = direction.y > 0.0f ? 2 : 3;
                place = Vec2(direction.x, direction.y > 0.0f ? direction.z : -direction.z) * (1.0f / size.y);
            } else {
                face  = direction.z > 0.0f ? 4 : 5;
                place = Vec2(direction.z > 0.0f ? direction.x : -direction.x, -direction.y) * (1.0f / size.z);
            }

            const auto get_index = [&](f32 value) {
                const f32 index = (value * 0.5f + 0.5f) * static_cast<f32>(cubemap.size);
                return std::min(static_cast<u32>(std::max(index, 0.0f)), cubemap.size - 1);
            };
            return cubemap.at(face, get_index(place.x), get_index(place.y));
        }

        [[nodiscard]] Cubemap halve(const Cubemap& source) {
            Cubemap result{.size = source.size / 2};
            result.pixels.resize(usize{6} * result.size * result.size);
            for (u32 face = 0; face < 6; ++face) {
                for (u32 y = 0; y < result.size; ++y) {
                    for (u32 x = 0; x < result.size; ++x) {
                        const Vec3 sum = source.at(face, x * 2, y * 2) + source.at(face, x * 2 + 1, y * 2)
                                         + source.at(face, x * 2, y * 2 + 1) + source.at(face, x * 2 + 1, y * 2 + 1);
                        result.at(face, x, y) = sum * 0.25f;
                    }
                }
            }

            return result;
        }

        /** @brief Direction around which a surface of this roughness reflects, seen along its normal. */
        struct Lobe {
            Vec3 direction; ///< Relative to a normal along Z.
            f32  weight = 0.0f;
            u32  mip    = 0; ///< Of the sharp images. Its pixels are as large as the gap to the next sample.
        };

        [[nodiscard]] std::vector<Lobe> make_lobes(f32 roughness, u32 size, u32 mip_count) {
            std::vector<Lobe> lobes;
            const f32         alpha = roughness * roughness;
            const f32         pixel = 4.0f * PI / (6.0f * static_cast<f32>(size) * static_cast<f32>(size));
            for (u32 i = 0; i < SAMPLES; ++i) {
                const f32  a      = (static_cast<f32>(i) + 0.5f) / static_cast<f32>(SAMPLES);
                const f32  b      = static_cast<f32>(i) * 0.61803399f;
                const f32  angle  = 2.0f * PI * (b - std::floor(b));
                const f32  cosine = std::sqrt((1.0f - a) / (1.0f + (alpha * alpha - 1.0f) * a));
                const f32  sine   = std::sqrt(std::max(1.0f - cosine * cosine, 0.0f));
                const Vec3 half(sine * std::cos(angle), sine * std::sin(angle), cosine);
                const Vec3 direction = half * (2.0f * cosine) - Vec3(0.0f, 0.0f, 1.0f);
                if (direction.z <= 0.0f) {
                    continue;
                }

                // With the viewer in front of the surface, the density of the samples is a quarter of the GGX term.
                const f32 base    = (cosine * cosine) * (alpha * alpha - 1.0f) + 1.0f;
                const f32 density = alpha * alpha / (PI * base * base) * 0.25f;
                const f32 area    = 1.0f / (static_cast<f32>(SAMPLES) * std::max(density, 1e-6f));
                const f32 mip     = 0.5f * std::log2(std::max(area / pixel, 1.0f)) + 0.5f;
                lobes.push_back({
                    .direction = direction,
                    .weight    = direction.z,
                    .mip       = std::min(static_cast<u32>(mip), mip_count - 1),
                });
            }

            return lobes;
        }

    } // namespace

    Vec3 get_cube_direction(u32 face, f32 x, f32 y) noexcept {
        switch (face) {
            case 0:
                return {1.0f, -y, -x};
            case 1:
                return {-1.0f, -y, x};
            case 2:
                return {x, 1.0f, y};
            case 3:
                return {x, -1.0f, -y};
            case 4:
                return {x, -y, 1.0f};
            default:
                return {-x, -y, -1.0f};
        }
    }

    void make_relative(Cubemap& cubemap) {
        Vec3 sum;
        f32  weight = 0.0f;
        for (u32 y = 0; y < cubemap.size; ++y) {
            for (u32 x = 0; x < cubemap.size; ++x) {
                const f32 scale = 2.0f / static_cast<f32>(cubemap.size);
                const f32 angle = get_solid_angle(
                    (static_cast<f32>(x) + 0.5f) * scale - 1.0f,
                    (static_cast<f32>(y) + 0.5f) * scale - 1.0f
                );
                for (u32 face = 0; face < 6; ++face) {
                    sum += cubemap.at(face, x, y) * angle;
                    weight += angle;
                }
            }
        }

        const Vec3 average = sum * (1.0f / weight);
        const f32  minimum = std::max(get_luminance(average) * MIN_COLOR_WEIGHT, 1e-12f);
        const Vec3 factor(
            1.0f / std::max(average.x, minimum),
            1.0f / std::max(average.y, minimum),
            1.0f / std::max(average.z, minimum)
        );
        for (Vec3& pixel : cubemap.pixels) {
            pixel = pixel * factor;
        }
    }

    std::vector<Cubemap> filter_by_roughness(const Cubemap& cubemap) {
        std::vector<Cubemap> sharp{cubemap};
        while (sharp.back().size > SMALLEST_MIP) {
            sharp.push_back(halve(sharp.back()));
        }

        const auto           mip_count = static_cast<u32>(sharp.size());
        std::vector<Cubemap> mips{cubemap};
        for (u32 mip = 1; mip < mip_count; ++mip) {
            const f32               roughness = static_cast<f32>(mip) / static_cast<f32>(mip_count - 1);
            const std::vector<Lobe> lobes     = make_lobes(roughness, cubemap.size, mip_count);
            Cubemap&                target    = mips.emplace_back(Cubemap{.size = cubemap.size >> mip});
            target.pixels.resize(usize{6} * target.size * target.size);
            const f32 scale = 2.0f / static_cast<f32>(target.size);
            for (u32 i = 0; i < target.pixels.size(); ++i) {
                const u32  face      = i / (target.size * target.size);
                const u32  x         = i % target.size;
                const u32  y         = i / target.size % target.size;
                const Vec3 normal    = math::normalize(get_cube_direction(
                    face,
                    (static_cast<f32>(x) + 0.5f) * scale - 1.0f,
                    (static_cast<f32>(y) + 0.5f) * scale - 1.0f
                ));
                const Vec3 helper    = std::abs(normal.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
                const Vec3 tangent   = math::normalize(math::cross(helper, normal));
                const Vec3 bitangent = math::cross(normal, tangent);
                Vec3       sum;
                f32        weight = 0.0f;
                for (const Lobe& lobe : lobes) {
                    const Vec3 direction =
                        tangent * lobe.direction.x + bitangent * lobe.direction.y + normal * lobe.direction.z;
                    sum += sample(sharp[lobe.mip], direction) * lobe.weight;
                    weight += lobe.weight;
                }

                target.pixels[i] = sum * (1.0f / weight);
            }
        }

        return mips;
    }

} // namespace wmoge::light_baking::detail
