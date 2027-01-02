#include "light_groups_cs.generated.hlsl"

// Average light, then its change along the three axes of the world.
float4 load_values(uint index) {
    const uint2 packed = values.Load2(index * 8);
    return f16tof32(uint4(packed.x & 0xFFFF, packed.x >> 16, packed.y & 0xFFFF, packed.y >> 16));
}

[numthreads(4, 4, 4)]
void light_groups_cs(uint3 probe : SV_DispatchThreadID) {
    const Update params = update[0];
    if (any(probe >= params.counts)) {
        return;
    }

    const uint probe_count = params.counts.x * params.counts.y * params.counts.z;
    const uint index       = probe.x + params.counts.x * (probe.y + params.counts.y * probe.z);
    float4     light[3]    = {(float4)0.0, (float4)0.0, (float4)0.0};
    for (uint group = 0; group < params.group_count; ++group) {
        for (uint channel = 0; channel < 3; ++channel) {
            light[channel] +=
                load_values((group * 3 + channel) * probe_count + index) * params.light[group][channel];
        }
    }

    uint3 texel = params.offset;
    for (uint axis = 0; axis < 3; ++axis) {
        texel[params.axes[axis]] += probe[axis];
    }

    red[texel]   = light[0];
    green[texel] = light[1];
    blue[texel]  = light[2];
}
