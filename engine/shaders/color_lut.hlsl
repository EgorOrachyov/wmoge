// Table that turns light into the colors of a display. Its steps follow brightness as people see it.
#pragma once

static const float LUT_SIZE = 48.0;
static const float LUT_MIN  = -12.0; // Powers of two.
static const float LUT_MAX  = 8.0;

float3 get_lut_coordinate(float3 color) {
    const float3 part = saturate((log2(max(color, exp2(LUT_MIN))) - LUT_MIN) / (LUT_MAX - LUT_MIN));
    return (part * (LUT_SIZE - 1.0) + 0.5) / LUT_SIZE;
}

float3 get_lut_color(uint3 texel) {
    return exp2(LUT_MIN + float3(texel) / (LUT_SIZE - 1.0) * (LUT_MAX - LUT_MIN));
}
