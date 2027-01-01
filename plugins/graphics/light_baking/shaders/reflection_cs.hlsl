#include "reflection_cs.generated.hlsl"

#include "trace.hlsl"

// Direction of a point on a face of a cubemap. The position lies between -1 and 1.
float3 get_cube_direction(uint face, float2 position) {
    const float x = position.x;
    const float y = position.y;
    switch (face) {
        case 0:
            return float3(1.0, -y, -x);
        case 1:
            return float3(-1.0, -y, x);
        case 2:
            return float3(x, 1.0, y);
        case 3:
            return float3(x, -1.0, -y);
        case 4:
            return float3(x, -y, 1.0);
        default:
            return float3(-x, -y, -1.0);
    }
}

[numthreads(8, 8, 1)]
void reflection_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    const uint index  = (constants.face * constants.size + pixel.y) * constants.size + pixel.x;
    float3     sum    = 0.0;
    float      behind = 0.0;
    for (uint i = 0; i < constants.path_count; ++i) {
        Random          random = make_random(index, constants.first_path + i);
        const float2    place  = (float2(pixel) + random.next2()) / float(constants.size) * 2.0 - 1.0;
        const PathLight light  = trace_path(constants.position, normalize(get_cube_direction(constants.face, place)), random);
        behind += light.starts_behind ? 1.0 : 0.0;
        for (uint light_group = 0; light_group < LIGHT_GROUPS; ++light_group) {
            sum += light.groups[light_group] * (light_group == SKY_GROUP ? constants.sky_luminance : 1.0);
        }
    }

    sums[index] += float4(sum, behind);
}
