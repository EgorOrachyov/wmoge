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

// Brightness, orange to blue, green to purple. Differences are easier to compare than in RGB.
float3 rgb_to_ycocg(float3 color) {
    return float3(
        dot(color, float3(0.25, 0.5, 0.25)),
        dot(color, float3(0.5, 0.0, -0.5)),
        dot(color, float3(-0.25, 0.5, -0.25)));
}

float3 ycocg_to_rgb(float3 color) {
    return float3(color.x + color.y - color.z, color.x + color.z, color.x - color.y - color.z);
}
