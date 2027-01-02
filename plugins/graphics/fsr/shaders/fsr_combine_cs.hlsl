#include "fsr_combine_cs.generated.hlsl"

#include "fsr.hlsl"

float4 SampleDilatedReactiveMasks(float2 uv) {
    return masks.SampleLevel(linear_clamp, uv, 0);
}

float2 LoadDilatedMotionVector(int2 pixel) {
    return near_motion[clamp_pixel(pixel, constants.size)];
}

float4 LoadHistory(int2 pixel) {
    return old_image[clamp_pixel(pixel, constants.output_size)];
}

int2 GetFarthestDepthMip1ResourceDimensions() {
    return max(int2(constants.size / 2), 1);
}

float SampleFarthestDepthMip1(float2 uv) {
    return half_far_distance.SampleLevel(linear_clamp, uv, 0);
}

float SampleLumaInstability(float2 uv) {
    return flicker.SampleLevel(linear_clamp, uv, 0);
}

float3 LoadInputColor(int2 pixel) {
    return light[clamp_pixel(pixel, constants.size)].rgb;
}

float LoadRwNewLocks(int2 pixel) {
    return locks[pixel];
}

// The first pass of the next image resets the texture.
void StoreNewLocks(int2 pixel, float value) {}

float DeltaPreExposure() {
    return exposure_change[0];
}

void StoreInternalColorAndWeight(int2 pixel, float4 value) {
    image[pixel] = value;
}

#include "fsr3upscaler/ffx_fsr3upscaler_sample.h"

#include "fsr3upscaler/ffx_fsr3upscaler_upsample.h"

#include "fsr3upscaler/ffx_fsr3upscaler_reproject.h"

#include "fsr3upscaler/ffx_fsr3upscaler_accumulate.h"

[numthreads(8, 8, 1)]
void fsr_combine_cs(uint2 pixel : SV_DispatchThreadID) {
    if (all(pixel < constants.output_size)) {
        Accumulate(int2(pixel));
    }
}
