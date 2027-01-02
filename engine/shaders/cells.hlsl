// Cells that divide the space in front of the camera. Each one has a bit for everything that reaches it.
#pragma once

#include "scene.hlsl"

// Also in view_cells_pass_internal.hpp.
static const uint3 CELL_COUNT = uint3(32, 18, 32);
static const uint  CELL_WORDS = 14;

// First words of the objects in a cell.
static const uint CELL_LIGHT_WORDS     = 8; // 256 lights
static const uint CELL_VOLUME_WORD     = 8; // 64 probe volumes
static const uint CELL_REFLECTION_WORD = 10; // 64 reflection probes
static const uint CELL_FOG_WORD        = 12; // 64 fog volumes

// Keeps the position of a wall away from the light behind it.
static const float PROBE_OFFSET = 0.1; // Meters.

// Roughest mip of the cubemaps.
static const float CUBEMAP_LAST_MIP = 6.0;
static const float SKY_LAST_MIP     = 4.0;

// Borders of the slices in meters. The first slice begins at the camera and the last one never ends.
static const float FIRST_CELL_END  = 0.5;
static const float LAST_CELL_BEGIN = 512.0;

float get_cell_slice_begin(uint slice) {
    return slice == 0 ? 0.0
                      : FIRST_CELL_END * pow(LAST_CELL_BEGIN / FIRST_CELL_END, float(slice - 1) / float(CELL_COUNT.z - 2));
}

uint get_cell_slice(float distance) {
    const float slices = float(CELL_COUNT.z - 2) / log2(LAST_CELL_BEGIN / FIRST_CELL_END);
    return uint(clamp(log2(distance / FIRST_CELL_END) * slices + 1.0, 0.0, float(CELL_COUNT.z - 1)));
}

uint get_first_cell_word(uint3 cell) {
    return (cell.x + CELL_COUNT.x * (cell.y + CELL_COUNT.y * cell.z)) * CELL_WORDS;
}

// Distance along the view direction in meters.
float get_view_distance(float3 position) {
    return -mul(get_view().view_from_world, float4(position, 1.0)).z;
}

uint3 get_cell(float2 pixel, float3 position) {
    const uint2 place = uint2(pixel * get_view().pixel_size * float2(CELL_COUNT.xy));
    return uint3(min(place, CELL_COUNT.xy - 1), get_cell_slice(max(get_view_distance(position), 1e-3)));
}
