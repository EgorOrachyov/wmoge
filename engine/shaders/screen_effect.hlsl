// Interface between the graphs of screen effects and the engine.
#pragma once

#include "screen_effect_cs.generated.hlsl"

#include "bindless.hlsl"
#include "scene.hlsl"

struct ScreenInput {
    float2 uv;     // Zero to one from the top left corner.
    float  aspect; // Width divided by height.
    float  time;   // Seconds.
};

float get_effect_parameter(uint index) {
    return values[0].parameters[index];
}

float2 get_effect_parameter2(uint index) {
    return float2(values[0].parameters[index], values[0].parameters[index + 1]);
}

float3 get_effect_parameter3(uint index) {
    return float3(get_effect_parameter2(index), values[0].parameters[index + 2]);
}

float4 get_effect_parameter4(uint index) {
    return float4(get_effect_parameter3(index), values[0].parameters[index + 3]);
}

float4 sample_effect_texture(uint slot, float2 uv) {
    const uint texture = values[0].textures[slot];
    return sample_texture_level(texture & 0xFFFF, texture >> 16, uv, 0.0);
}

// Direction from a normal map, with z toward the viewer.
float3 unpack_effect_normal(float2 value) {
    const float2 xy = value * 2.0 - 1.0;
    return float3(xy, sqrt(saturate(1.0 - dot(xy, xy))));
}

float3 sample_image(float2 uv) {
    return image.SampleLevel(linear_clamp, uv, 0).rgb;
}

// Value of the depth texture. The image has no offset of the camera, but the surfaces have.
float load_depth(float2 uv) {
    const int2 size = int2(get_view().resolution);
    return depth[clamp(int2((uv + get_view().jitter) * float2(size)), 0, size - 1)];
}

// Meters along the view direction. The sky is 100 km away.
float get_screen_depth(float2 uv) {
    return min(get_view().near_distance / max(load_depth(uv), 1e-9), 1e5);
}

float3 get_screen_position(float2 uv) {
    return get_world_position(uv + get_view().jitter, max(load_depth(uv), get_view().near_distance * 1e-5));
}

// World space. Zero for the sky and without a G-buffer.
float3 get_screen_normal(float2 uv) {
    if (constants.has_normal == 0 || load_depth(uv) == 0.0) {
        return 0.0;
    }

    const int2 size = int2(get_view().resolution);
    return normalize(
        normal[clamp(int2((uv + get_view().jitter) * float2(size)), 0, size - 1)].xyz * 2.0 - 1.0);
}

// Average of a disk. The radius is a part of the image height.
float3 blur_disk(ScreenInput input, float2 uv, float radius, uint count) {
    float3 sum = 0.0;
    for (uint i = 0; i < count; ++i) {
        const float angle = float(i) * 2.39996323;
        const float reach = sqrt((float(i) + 0.5) / float(count)) * radius;
        sum += sample_image(uv + float2(cos(angle) / input.aspect, sin(angle)) * reach);
    }

    return sum / float(count);
}

// Average of a line around a point. The offset leads from its start to its end in parts of the image.
float3 blur_line(float2 uv, float2 offset, uint count) {
    float3 sum = 0.0;
    for (uint i = 0; i < count; ++i) {
        sum += sample_image(uv + offset * ((float(i) + 0.5) / float(count) - 0.5));
    }

    return sum / float(count);
}
