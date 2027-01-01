#include "debug_history_cs.generated.hlsl"

#include "color.hlsl"
#include "taa.hlsl"

[numthreads(8, 8, 1)]
void debug_history_cs(uint2 pixel : SV_DispatchThreadID) {
    if (all(pixel < uint2(get_view().resolution))) {
        const bool  is_valid   = find_history(pixel, depth, motion, history, linear_clamp).is_valid;
        const float brightness = linear_to_srgb(get_luminance(light[pixel].rgb).xxx).x * 0.5;
        output[pixel]          = float4(is_valid ? brightness.xxx : float3(1.0, 0.2, 0.1), 1.0);
    }
}
