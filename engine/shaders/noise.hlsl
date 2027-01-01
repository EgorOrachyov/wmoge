// Cheap noise for effects that take few samples.
#pragma once

static const float FRAME_SHIFT = 5.588238;

// Interleaved gradient noise by Jorge Jimenez. Neighboring pixels get very different values between zero and one.
float get_gradient_noise(float2 pixel) {
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

// The same noise with another pattern in every frame. TAA turns 64 of them into a smooth value.
float get_gradient_noise(uint2 pixel, uint frame) {
    return get_gradient_noise(float2(pixel) + FRAME_SHIFT * float(frame % 64));
}

// White noise between zero and one.
float get_white_noise(uint2 pixel, uint seed) {
    uint state = pixel.x * 1664525 + pixel.y * 22695477 + seed * 1013904223;
    state      = ((state >> ((state >> 28) + 4)) ^ state) * 277803737;
    return float((state >> 22) ^ state) / 4294967295.0;
}
