#include "fsr_reactivity_cs.generated.hlsl"

#include "fsr.hlsl"

float LoadReconstructedPrevDepth(int2 pixel) {
    return asfloat(previous_depth[clamp_pixel(pixel, constants.size)]);
}

float2 LoadDilatedMotionVector(int2 pixel) {
    return near_motion[clamp_pixel(pixel, constants.size)];
}

float LoadDilatedDepth(int2 pixel) {
    return near_depth[clamp_pixel(pixel, constants.size)];
}

float LoadReactiveMask(int2 pixel) {
    return reactive[clamp_pixel(pixel, constants.size)];
}

// The engine has no second mask.
int2 GetTransparencyAndCompositionMaskResourceDimensions() {
    return 1;
}

float SampleTransparencyAndCompositionMask(float2 uv) {
    return 0.0;
}

float SampleAccumulation(float2 uv) {
    return constants.has_history != 0 ? old_accumulation.SampleLevel(linear_clamp, uv, 0) : 0.0;
}

float SampleShadingChange(float2 uv) {
    return shading_change.SampleLevel(linear_clamp, uv, 0);
}

float LoadCurrentLuma(int2 pixel) {
    return brightness[clamp_pixel(pixel, constants.size)];
}

void StoreDilatedReactiveMasks(int2 pixel, float4 value) {
    masks[pixel] = value;
}

void StoreNewLocks(int2 pixel, float value) {
    if (all(pixel >= 0) && all(pixel < int2(constants.output_size))) {
        locks[pixel] = value;
    }
}

void StoreAccumulation(int2 pixel, float value) {
    accumulation[pixel] = value;
}

#include "fsr3upscaler/ffx_fsr3upscaler_sample.h"

#include "fsr3upscaler/ffx_fsr3upscaler_prepare_reactivity.h"

[numthreads(8, 8, 1)]
void fsr_reactivity_cs(uint2 pixel : SV_DispatchThreadID) {
    if (all(pixel < constants.size)) {
        PrepareReactivity(int2(pixel));
    }
}
