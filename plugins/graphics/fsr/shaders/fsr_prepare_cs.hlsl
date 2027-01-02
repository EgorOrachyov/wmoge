#include "fsr_prepare_cs.generated.hlsl"

#include "fsr.hlsl"

float LoadInputDepth(int2 pixel) {
    return depth[clamp_pixel(pixel, constants.size)];
}

float2 LoadInputMotionVector(int2 pixel) {
    return motion[clamp_pixel(pixel, constants.size)];
}

float3 LoadInputColor(int2 pixel) {
    return light[clamp_pixel(pixel, constants.size)].rgb;
}

void StoreReconstructedDepth(int2 pixel, float value) {
    InterlockedMax(previous_depth[pixel], asuint(value));
}

void StoreDilatedMotionVector(int2 pixel, float2 value) {
    near_motion[pixel] = value;
}

void StoreDilatedDepth(int2 pixel, float value) {
    near_depth[pixel] = value;
}

void StoreFarthestDepth(int2 pixel, float value) {
    far_distance[pixel] = value;
}

void StoreCurrentLuma(int2 pixel, float value) {
    brightness[pixel] = value;
}

#include "fsr3upscaler/ffx_fsr3upscaler_sample.h"

#include "fsr3upscaler/ffx_fsr3upscaler_prepare_inputs.h"

[numthreads(8, 8, 1)]
void fsr_prepare_cs(uint2 pixel : SV_DispatchThreadID) {
    if (all(pixel < constants.size)) {
        PrepareInputs(int2(pixel));
    }
}
