#include "debug_sky_cs.generated.hlsl"

#include "brdf.hlsl"
#include "cells.hlsl"
#include "shadows.hlsl"
#include "sky_tiles.hlsl"

[numthreads(8, 8, 1)]
void debug_sky_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (any(float2(pixel) >= view.resolution)) {
        return;
    }

    const float2 uv    = (float2(pixel) + 0.5) * view.pixel_size;
    float3       color = float3(0.1, 0.2, 0.4);
    if (depth[pixel] > 0.0) {
        color = get_cloud_shadow(get_world_position(uv, depth[pixel])) * 0.7;
    } else {
        color = lerp(1.0, color, clouds.SampleLevel(linear_clamp, uv, 0).a);
    }

    // Tiles that do not draw any sky are red.
    color.r += mask[pixel / SKY_TILE_SIZE] > 0.0 ? 0.0 : 0.3;
    output[pixel] = float4(color, 1.0);
}

// One panorama for each mip, from sharp to rough.
[numthreads(8, 8, 1)]
void debug_cubemap_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (any(float2(pixel) >= view.resolution)) {
        return;
    }

    const float2 uv        = (float2(pixel) + 0.5) * view.pixel_size;
    const float  row       = uv.y * (SKY_LAST_MIP + 1.0);
    const float2 angles    = float2(uv.x * 2.0 - 1.0, 0.5 - frac(row)) * PI;
    const float3 direction = float3(sin(angles.x) * cos(angles.y), sin(angles.y), -cos(angles.x) * cos(angles.y));
    const float3 light     = sky_cubemap.SampleLevel(linear_clamp, direction, floor(row)).rgb * view.exposure;
    output[pixel]          = float4(sqrt(light / (light + 1.0)), 1.0);
}
