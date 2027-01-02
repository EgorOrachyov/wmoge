// Light of the clouds along a ray. Shaders that include this file declare the same bindings as for `clouds.hlsl`.
#pragma once

#include "clouds.hlsl"
#include "phase.hlsl"

static const float PLANET_RADIUS = 6360000.0; // Meters.
static const float MAX_DISTANCE  = 60000.0;   // At which the clouds end.
static const float MAX_WAY       = 25000.0;   // Through the layer.
static const uint  SUN_STEPS     = 6;

// Distance to a height above the camera over the round planet.
float get_distance_to_height(float rise, float height) {
    const float curve = (1.0 - rise * rise) / (2.0 * PLANET_RADIUS);
    return 2.0 * height / (rise + sqrt(rise * rise + 4.0 * curve * height));
}

// Part of the sunlight that arrives through the clouds above, for several orders of scattering at once. Each order
// passes more easily and spreads more evenly than the one before, an approximation by Magnus Wrenninge.
float get_sunlight(CloudInfo info, float2 position, float height, float3 to_sun, float cosine, float noise) {
    float depth = 0.0;
    float begin = 0.0;
    for (uint i = 0; i < SUN_STEPS; ++i) {
        const float part = float(i + 1) / float(SUN_STEPS);
        const float end  = info.thickness * part * part;
        const float way  = lerp(begin, end, noise);
        depth += get_cloud_density(
                     info, position + to_sun.xz * way, height + to_sun.y * way / info.thickness, i < 2)
            * (end - begin);
        begin = end;
    }

    float sum      = 0.0;
    float strength = 1.0;
    float shape    = 1.0;
    for (uint order = 0; order < 4; ++order) {
        const float phase = lerp(get_phase(0.8 * shape, cosine), get_phase(-0.3 * shape, cosine), 0.3);
        sum += strength * phase * exp(-depth * shape);
        strength *= 0.65;
        shape *= 0.4;
    }

    return sum;
}

struct Clouds {
    float3 light;    // Nits.
    float  passed;   // Part of the sky behind them that is visible.
    float  distance; // Meters.
};

// The camera is always below the clouds.
Clouds march_clouds(CloudInfo info, float3 camera, float3 direction, float3 to_sun, uint step_count, float noise) {
    const float base    = max(info.base_height - camera.y, 1.0);
    const float horizon = -sqrt(2.0 * max(camera.y, 0.0) / PLANET_RADIUS);
    const float begin   = get_distance_to_height(direction.y, base);
    Clouds      result;
    result.light    = 0.0;
    result.passed   = 1.0;
    result.distance = min(begin, MAX_DISTANCE);
    if (direction.y <= horizon || begin >= MAX_DISTANCE) {
        return result;
    }

    const float end    = min(get_distance_to_height(direction.y, base + info.thickness), begin + MAX_WAY);
    const float step   = (end - begin) / float(step_count);
    const float cosine = dot(direction, to_sun);
    const float curve  = (1.0 - direction.y * direction.y) / (2.0 * PLANET_RADIUS);
    float       sum    = 0.0;
    for (uint i = 0; i < step_count && result.passed > 0.01; ++i) {
        const float  way      = begin + (float(i) + noise) * step;
        const float2 position = camera.xz + direction.xz * way;
        const float  height   = (way * (direction.y + curve * way) - base) / info.thickness;
        const float  density  = get_cloud_density(info, position, height, true);
        if (density <= 0.0) {
            continue;
        }

        // Ambient light comes mostly from above.
        const float3 sun    = info.sun_light * get_sunlight(info, position, height, to_sun, cosine, noise);
        const float3 source = sun + info.ambient * lerp(0.3, 1.0, saturate(height));
        const float  part   = result.passed * (1.0 - exp(-density * step));
        result.light += source * part;
        sum += way * part;
        result.passed -= part;
    }

    if (result.passed < 1.0) {
        result.distance = sum / (1.0 - result.passed);
    }

    // Distant clouds disappear in the haze.
    const float visible = 1.0 - smoothstep(0.5, 1.0, begin / MAX_DISTANCE);
    result.light *= visible;
    result.passed = lerp(1.0, result.passed, visible);
    return result;
}
