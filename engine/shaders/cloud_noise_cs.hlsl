#include "cloud_noise_cs.generated.hlsl"

static const float SHAPE_SIZE  = 128.0;
static const float DETAIL_SIZE = 32.0;

// Cells are at most one period below zero, because the remainder of negative numbers is not defined.
float3 get_random(int3 cell, int period) {
    uint3 state = uint3(cell + period) % uint(period) + uint(period) * 101;
    state       = state * 1664525 + 1013904223;
    state.x += state.y * state.z;
    state.y += state.z * state.x;
    state.z += state.x * state.y;
    state ^= state >> 16;
    state.x += state.y * state.z;
    state.y += state.z * state.x;
    state.z += state.x * state.y;
    return float3(state >> 8) / 16777215.0;
}

// Round blobs by Steven Worley: one in the middle of each blob, zero far away.
float get_blobs(float3 place, int period) {
    const float3 scaled  = place * float(period);
    const int3   cell    = int3(floor(scaled));
    float        nearest = 1.0;
    for (int z = -1; z <= 1; ++z) {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                const int3   neighbor = cell + int3(x, y, z);
                const float3 offset   = float3(neighbor) + get_random(neighbor, period) - scaled;
                nearest               = min(nearest, dot(offset, offset));
            }
        }
    }

    return 1.0 - sqrt(nearest);
}

// Smooth noise by Ken Perlin from about -1 to 1.
float get_waves(float3 place, int period) {
    const float3 scaled = place * float(period);
    const int3   cell   = int3(floor(scaled));
    const float3 local  = scaled - float3(cell);
    const float3 eased = local * local * local * (local * (local * 6.0 - 15.0) + 10.0);
    float        sum    = 0.0;
    for (uint i = 0; i < 8; ++i) {
        const int3   corner   = int3(i & 1, i >> 1 & 1, i >> 2);
        const float3 gradient = get_random(cell + corner, period) * 2.0 - 1.0;
        const float3 weights  = lerp(1.0 - eased, eased, float3(corner));
        sum += dot(gradient, local - float3(corner)) * weights.x * weights.y * weights.z;
    }

    return sum * 1.5;
}

float get_blob_sum(float3 place, int period) {
    return get_blobs(place, period) * 0.625 + get_blobs(place, period * 2) * 0.25 + get_blobs(place, period * 4) * 0.125;
}

// Large connected shapes with round borders.
[numthreads(4, 4, 4)]
void shape_cs(uint3 cell : SV_DispatchThreadID) {
    const float3 place = (float3(cell) + 0.5) / SHAPE_SIZE;
    float        waves = 0.0;
    float        size  = 1.0;
    for (int period = 4; period <= 32; period *= 2) {
        waves += get_waves(place, period) * size;
        size *= 0.5;
    }

    // Spread the values, so that the coverage selects about the same part of them.
    const float blobs = get_blob_sum(place, 6);
    const float mixed = saturate(0.5 + 0.5 * waves) * 0.5 + blobs * 0.5;
    output[cell]      = smoothstep(0.2, 0.8, mixed);
}

[numthreads(4, 4, 4)]
void detail_cs(uint3 cell : SV_DispatchThreadID) {
    output[cell] = saturate(get_blob_sum((float3(cell) + 0.5) / DETAIL_SIZE, 3));
}
