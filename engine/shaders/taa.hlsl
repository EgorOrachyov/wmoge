// Use of the previous image by TAA.
#pragma once

#include "motion.hlsl"

struct HistoryPosition {
    float2 uv;
    bool   is_valid; // False outside the image and for surfaces that were hidden.
};

// The previous image contains its depth as alpha.
HistoryPosition find_history(
    uint2             pixel,
    Texture2D<float>  depth,
    Texture2D<float4> motion,
    Texture2D<float4> history,
    SamplerState      linear_clamp) {
    // The nearest surface moves the edge, including the pixels beside it.
    const int2 last          = int2(get_view().resolution) - 1;
    uint2      nearest_pixel = pixel;
    float      nearest_depth = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const uint2 neighbor       = clamp(int2(pixel) + int2(x, y), 0, last);
            const float neighbor_depth = depth[neighbor];
            if (neighbor_depth > nearest_depth) {
                nearest_depth = neighbor_depth;
                nearest_pixel = neighbor;
            }
        }
    }

    HistoryPosition result;
    result.uv       = (float2(pixel) + 0.5) * get_view().pixel_size
                - get_pixel_motion(nearest_pixel, nearest_depth, motion[nearest_pixel].xy);
    result.is_valid = all(result.uv >= 0.0) && all(result.uv <= 1.0);

    // Something else was in front of the surface. Moving objects count as standing still, which is close enough.
    const float4 previous       = get_previous_clip(nearest_pixel, nearest_depth);
    const float4 old_depths     = history.GatherAlpha(linear_clamp, result.uv);
    const float  farthest_depth = min(min(old_depths.x, old_depths.y), min(old_depths.z, old_depths.w));
    if (farthest_depth > previous.z / previous.w * 1.1 + 1e-5) {
        result.is_valid = false;
    }

    return result;
}
