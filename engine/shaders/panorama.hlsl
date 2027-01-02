#pragma once

#include "bindless.hlsl"
#include "brdf.hlsl"

// Color of an image of all directions, with the horizon in the middle and -Z in the center.
float3 sample_panorama(uint texture, float3 direction, float pixel_angle) {
    uint width, height;
    g_textures[NonUniformResourceIndex(texture & 0xFFFF)].GetDimensions(width, height);
    const float2 uv = float2(
        atan2(direction.x, -direction.z) / (2.0 * PI) + 0.5, acos(clamp(direction.y, -1.0, 1.0)) / PI);
    const float mip = max(log2(pixel_angle * float(height) / PI), 0.0);
    return sample_texture_level(texture & 0xFFFF, texture >> 16, uv, mip).rgb;
}
