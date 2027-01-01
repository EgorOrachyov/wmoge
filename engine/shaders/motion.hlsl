// Motion of pixels between two images.
#pragma once

#include "scene.hlsl"

// Coordinate of a pixel without the offset of the camera.
float2 get_steady_uv(uint2 pixel) {
    return (float2(pixel) + 0.5) * get_view().pixel_size - get_view().jitter;
}

// Previous position of a point that does not move, in clip space. The sky is infinitely far away.
float4 get_previous_clip(uint2 pixel, float depth) {
    const View   view     = get_view();
    const float2 uv       = (float2(pixel) + 0.5) * view.pixel_size;
    const float4 position = mul(view.world_from_clip, float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0));
    return mul(view.previous_clip_from_world, position);
}

// Motion since the previous image in parts of its size. The G-buffer contains none for the sky.
float2 get_pixel_motion(uint2 pixel, float depth, float2 gbuffer_motion) {
    return depth > 0.0 ? gbuffer_motion : get_steady_uv(pixel) - get_uv(get_previous_clip(pixel, 0.0));
}
