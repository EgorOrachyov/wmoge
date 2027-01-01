#include "copy_vs_ps.generated.hlsl"

#include "color.hlsl"
#include "fullscreen.hlsl"

float4 copy_ps(float4 position : SV_Position) : SV_Target {
    const float3 color = image[uint2(position.xy)].rgb;
    return float4(constants.is_srgb_target != 0 ? srgb_to_linear(color) : color, 1.0);
}
