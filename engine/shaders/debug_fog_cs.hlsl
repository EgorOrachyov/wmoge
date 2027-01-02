#include "debug_fog_cs.generated.hlsl"

#include "color.hlsl"
#include "fog.hlsl"

[numthreads(8, 8, 1)]
void debug_fog_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (any(float2(pixel) >= view.resolution)) {
        return;
    }

    const float distance = view.near_distance / max(depth[pixel], 1e-9);
    const Fog   fog      = get_fog((float2(pixel) + 0.5) * view.pixel_size, distance);
    output[pixel]        = float4(linear_to_srgb(fog.light), 1.0);
}
