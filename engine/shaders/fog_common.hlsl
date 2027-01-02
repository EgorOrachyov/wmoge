// Grid in front of the camera that contains fog. Shaders that include this file declare `fog_info` in set 2.
#pragma once

#include "brdf.hlsl"
#include "noise.hlsl"
#include "scene.hlsl"

// Places in the grid from zero to one. Cells near the camera are thinner.
float get_fog_slice(FogInfo info, float distance) {
    return sqrt(max(distance, 0.0) / info.grid_distance);
}

float get_fog_distance(FogInfo info, float slice) {
    return info.grid_distance * slice * slice;
}

// Way from the camera to a distance of one meter along the view.
float3 get_fog_ray(float2 uv) {
    const View view = get_view();
    return get_world_position(uv, view.near_distance) - view.camera_position;
}

float get_height_density(FogInfo info, float height) {
    return info.density * exp(-max(height - info.base_height, 0.0) / info.falloff);
}

// Part of the light that is scattered by an angle, per steradian, by Henyey and Greenstein. The cosine is one if the
// light goes straight on.
float get_phase(float anisotropy, float cosine) {
    const float squared = anisotropy * anisotropy;
    const float base    = max(1.0 + squared - 2.0 * anisotropy * cosine, 1e-4);
    return (1.0 - squared) / (4.0 * PI * base * sqrt(base));
}

// Place inside of a cell that changes with each frame, so the history contains all of it.
float3 get_fog_cell_offset(uint3 cell, uint frame) {
    const float2 step = float2(0.7548777, 0.5698403);
    return float3(
        frac(0.5 + float(frame % 64) * step), get_gradient_noise(cell.xy + cell.z * uint2(5, 3), frame));
}
