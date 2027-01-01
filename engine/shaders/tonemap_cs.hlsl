#include "tonemap_cs.generated.hlsl"

#include "color.hlsl"

// Filmic curve by Narkowicz, fitted to ACES.
float3 apply_tone_curve(float3 color) {
    return saturate((color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14));
}

[numthreads(8, 8, 1)]
void tonemap_cs(uint2 pixel : SV_DispatchThreadID) {
    uint2 size;
    output.GetDimensions(size.x, size.y);
    if (all(pixel < size)) {
        output[pixel] = float4(linear_to_srgb(apply_tone_curve(light[pixel].rgb)), 1.0);
    }
}
