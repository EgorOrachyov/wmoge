#include "fog_apply_cs.generated.hlsl"

#include "fog.hlsl"

[numthreads(8, 8, 1)]
void fog_apply_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (any(float2(pixel) >= view.resolution)) {
        return;
    }

    // The sky is farther away than any fog.
    const float2 uv       = (float2(pixel) + 0.5) * view.pixel_size;
    const float  distance = view.near_distance / max(depth[pixel], 1e-9);
    const float4 color    = light[pixel];
    const Fog    fog      = get_fog(uv, distance);
    output[pixel]         = float4(color.rgb * fog.transmittance + fog.light, color.a);
}
