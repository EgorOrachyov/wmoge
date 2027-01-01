// Conversion between color spaces.
#pragma once

float get_luminance(float3 color) {
    return dot(color, float3(0.2126, 0.7152, 0.0722));
}

float3 linear_to_srgb(float3 color) {
    color = saturate(color);
    return lerp(1.055 * pow(color, 1.0 / 2.4) - 0.055, color * 12.92, step(color, 0.0031308));
}

float3 srgb_to_linear(float3 color) {
    return lerp(pow((color + 0.055) / 1.055, 2.4), color / 12.92, step(color, 0.04045));
}
