#include "depth_pyramid_cs.generated.hlsl"

groupshared float2 s_depths[8][8];

// Farthest is the smallest value, because depth is reversed.
float2 combine(float2 a, float2 b) {
    return float2(min(a.x, b.x), max(a.y, b.y));
}

float2 load_source(uint2 position) {
    // The pyramid is larger than the image, so the border is repeated.
    const float2 value = source.Load(uint3(min(position, constants.source_size - 1), 0));
    return constants.is_depth != 0 ? value.xx : value;
}

[numthreads(8, 8, 1)]
void depth_pyramid_cs(uint2 id : SV_DispatchThreadID, uint2 local : SV_GroupThreadID, uint2 group : SV_GroupID) {
    const uint2  corner = id * 2;
    const float2 value  = combine(
        combine(load_source(corner), load_source(corner + uint2(1, 0))),
        combine(load_source(corner + uint2(0, 1)), load_source(corner + uint2(1, 1))));
    mip0[id]                   = value;
    s_depths[local.y][local.x] = value;

    for (uint step = 1; step < 8; step *= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (all(local % (step * 2) == 0)) {
            const float2 result = combine(
                combine(s_depths[local.y][local.x], s_depths[local.y][local.x + step]),
                combine(s_depths[local.y + step][local.x], s_depths[local.y + step][local.x + step]));
            s_depths[local.y][local.x] = result;

            const uint2 target = id / (step * 2);
            if (step == 1) {
                mip1[target] = result;
            } else if (step == 2) {
                mip2[target] = result;
            } else {
                mip3[target] = result;
            }
        }
    }
}
