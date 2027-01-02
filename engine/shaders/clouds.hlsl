// Shape of the clouds. Shaders that include this file declare `cloud_info`, `shape_noise`, `detail_noise` and
// `linear_wrap`.
#pragma once

#include "bindless.hlsl"

static const float SHAPE_WIDTH   = 6000.0;  // Meters after which the noise repeats.
static const float DETAIL_WIDTH  = 700.0;
static const float WEATHER_WIDTH = 47000.0; // Of the noise that replaces the weather map.

// Coverage and kind of the clouds at a place, both from zero to one. Low values of the kind are flat clouds.
float2 get_weather(CloudInfo info, float2 place) {
    if (info.weather_frequency > 0.0) {
        const float2 map = sample_texture_level(
                               info.weather_map & 0xFFFF,
                               info.weather_map >> 16,
                               place * info.weather_frequency,
                               0.0).rg;
        return float2(map.r * info.coverage, map.g);
    }

    const float noise = shape_noise.SampleLevel(linear_wrap, float3(place.x, 0.37 * WEATHER_WIDTH, place.y) / WEATHER_WIDTH, 0);
    const float range = info.coverage * (1.0 - info.coverage) * 1.6; // No change where the sky is clear or covered.
    return float2(saturate(info.coverage + (noise - 0.5) * range), saturate(0.3 + 0.7 * noise));
}

// Part of the light that is lost per meter. The height is zero at the base and one at the top of the layer.
float get_cloud_density(CloudInfo info, float2 position, float height, bool has_detail) {
    const float2 place   = position + info.offset;
    const float2 weather = get_weather(info, place);
    if (weather.x <= 0.0 || height <= 0.0 || height >= 1.0) {
        return 0.0;
    }

    // Flat below, round above. Full coverage closes the gaps.
    const float  top     = lerp(0.4, 1.0, weather.y);
    const float  profile = smoothstep(0.0, 0.07, height) * (1.0 - smoothstep(top * 0.3, top, height));
    const float  filled  = weather.x * profile * lerp(1.0, 1.5, weather.x * weather.x);
    const float3 spot    = float3(place.x, height * info.thickness, place.y);
    const float  shape   = shape_noise.SampleLevel(linear_wrap, spot / SHAPE_WIDTH, 0);
    float        density = saturate((shape - 1.0 + filled) / max(filled, 1e-3));
    if (has_detail && density > 0.0) {
        const float detail = detail_noise.SampleLevel(linear_wrap, spot / DETAIL_WIDTH, 0);
        density            = saturate(density - (1.0 - detail) * 0.35 * (1.0 - density));
    }

    return density * info.density;
}
