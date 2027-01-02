#include "fsr_changes_cs.generated.hlsl"

#include "fsr.hlsl"

float LoadCurrentLuma(int2 pixel) {
    return brightness[clamp_pixel(pixel, constants.size)];
}

float LoadPreviousLuma(int2 pixel) {
    return old_brightness[clamp_pixel(pixel, constants.size)];
}

float2 LoadDilatedMotionVector(int2 pixel) {
    return near_motion[clamp_pixel(pixel, constants.size)];
}

float DeltaPreExposure() {
    return exposure_change[0];
}

// The header also contains a pass for a whole pyramid, which would need these functions. Later passes read only three
// mips, so one group of this shader writes its own part of them without any exchange between groups.
uint MipCount() {
    return 0;
}

uint NumWorkGroups() {
    return 0;
}

uint2 WorkGroupOffset() {
    return 0;
}

float2 RWLoadPyramid(int2 pixel, uint mip) {
    return 0.0;
}

void StorePyramid(int2 pixel, float2 value, uint mip) {}

void SPD_IncreaseAtomicCounter(inout uint counter) {}

void SPD_ResetAtomicCounter() {}

#define FFX_SPD_NO_WAVE_OPERATIONS 1
#include "fsr3upscaler/ffx_fsr3upscaler_shading_change_pyramid.h"

groupshared float3 s_values[8][8]; // Change, its sign and the far distance

[numthreads(8, 8, 1)]
void fsr_changes_cs(uint2 pixel : SV_DispatchThreadID, uint2 local : SV_GroupThreadID) {
    const float2 change        = SpdLoadSourceImage(float2(pixel), 0).xy;
    s_values[local.y][local.x] = float3(change, far_distance[clamp_pixel(int2(pixel), constants.size)]);

    for (uint step = 1; step < 8; step *= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (any(local % (step * 2) != 0)) {
            continue;
        }

        const float3 result = (s_values[local.y][local.x] + s_values[local.y][local.x + step]
                               + s_values[local.y + step][local.x] + s_values[local.y + step][local.x + step])
                              * 0.25;
        s_values[local.y][local.x] = result;

        const uint2 target = pixel / (step * 2);
        if (any(target >= max(constants.size / (step * 2), 1))) {
            continue;
        }

        if (step == 1) {
            mip0[target]              = result.xy;
            half_far_distance[target] = result.z;
        } else if (step == 2) {
            mip1[target] = result.xy;
        } else {
            mip2[target] = result.xy;
        }
    }
}
