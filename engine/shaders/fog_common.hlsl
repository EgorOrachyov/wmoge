// Grid in front of the camera that contains fog. Shaders that include this file declare `fog_info` in set 2.
#pragma once

#include "noise.hlsl"
#include "phase.hlsl"
#include "scene.hlsl"

// Places in the grid from zero to one. Cells near the camera are thinner.
float get_fog_slice(FogInfo info, float distance) {
    return sqrt(max(distance, 0.0) / info.grid_distance);
}

float get_fog_distance(FogInfo info, float slice) {
    return info.grid_distance * slice * slice;
}

float get_height_density(FogInfo info, float height) {
    return info.density * exp(-max(height - info.base_height, 0.0) / info.falloff);
}

// Place inside of a cell that changes with each frame, so the history contains all of it.
float3 get_fog_cell_offset(uint3 cell, uint frame) {
    const float2 step = float2(0.7548777, 0.5698403);
    return float3(
        frac(0.5 + float(frame % 64) * step), get_gradient_noise(cell.xy + cell.z * uint2(5, 3), frame));
}
