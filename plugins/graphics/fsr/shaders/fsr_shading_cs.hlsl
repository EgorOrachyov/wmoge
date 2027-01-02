#include "fsr_shading_cs.generated.hlsl"

#include "fsr.hlsl"

int2 GetSPDMipDimensions(uint mip) {
    uint2 size;
    uint  mip_count;
    changes.GetDimensions(mip, size.x, size.y, mip_count);
    return int2(size);
}

float2 SampleSPDMipLevel(float2 uv, uint mip) {
    return changes.SampleLevel(linear_clamp, uv, mip);
}

void StoreShadingChange(int2 pixel, float value) {
    shading_change[pixel] = value;
}

#include "fsr3upscaler/ffx_fsr3upscaler_shading_change.h"

[numthreads(8, 8, 1)]
void fsr_shading_cs(uint2 pixel : SV_DispatchThreadID) {
    ShadingChange(int2(pixel));
}
