// Reads the image of the whole sky. Shaders that include this file declare it as `sky_view`, and everything for `sky.hlsl`.
#pragma once

#include "sky.hlsl"

// Light of the air for one lux above it, without the sun.
float3 get_sky_light(float altitude, float3 direction, float3 to_sun) {
    const float azimuth =
        dot(direction.xz, to_sun.xz) / max(length(direction.xz) * length(to_sun.xz), 1e-6);
    return sky_view.SampleLevel(linear_clamp, get_sky_view_uv(altitude, direction.y, azimuth), 0).rgb;
}
