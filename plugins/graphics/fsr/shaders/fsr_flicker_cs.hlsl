#include "fsr_flicker_cs.generated.hlsl"

#include "fsr.hlsl"

float4 SampleDilatedReactiveMasks(float2 uv) {
    return masks.SampleLevel(linear_clamp, uv, 0);
}

float2 LoadDilatedMotionVector(int2 pixel) {
    return near_motion[clamp_pixel(pixel, constants.size)];
}

float4 SampleLumaHistory(float2 uv) {
    return constants.has_history != 0 ? old_flicker_history.SampleLevel(linear_clamp, uv, 0) : float4(0.0, 0.0, 0.0, 0.0);
}

int2 GetFarthestDepthMip1ResourceDimensions() {
    return max(int2(constants.size / 2), 1);
}

float SampleFarthestDepthMip1(float2 uv) {
    return half_far_distance.SampleLevel(linear_clamp, uv, 0);
}

float SampleCurrentLuma(float2 uv) {
    return brightness.SampleLevel(linear_clamp, uv, 0);
}

float DeltaPreExposure() {
    return exposure_change[0];
}

void StoreLumaHistory(int2 pixel, float4 value) {
    flicker_history[pixel] = value;
}

void StoreLumaInstability(int2 pixel, float value) {
    flicker[pixel] = value;
}

#include "fsr3upscaler/ffx_fsr3upscaler_luma_instability.h"

[numthreads(8, 8, 1)]
void fsr_flicker_cs(uint2 pixel : SV_DispatchThreadID) {
    if (all(pixel < constants.size)) {
        LumaInstability(int2(pixel));
    }
}
