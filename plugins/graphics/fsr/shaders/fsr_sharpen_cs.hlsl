#include "fsr_sharpen_cs.generated.hlsl"

#include "fsr.hlsl"

float4 LoadRCAS_Input(int2 pixel) {
    return image[clamp_pixel(pixel, constants.output_size)];
}

uint4 RCASConfig() {
    return uint4(asuint(constants.sharpness), 0, 0, 0);
}

void StoreUpscaledOutput(int2 pixel, float3 color) {
    if (all(pixel < int2(constants.output_size))) {
        output[pixel] = float4(color, 1.0);
    }
}

#include "fsr3upscaler/ffx_fsr3upscaler_rcas.h"

[numthreads(64, 1, 1)]
void fsr_sharpen_cs(uint3 local : SV_GroupThreadID, uint3 group : SV_GroupID, uint3 id : SV_DispatchThreadID) {
    RCAS(local, group, id);
}
