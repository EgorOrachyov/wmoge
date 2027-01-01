#include "copy_vs_ps.generated.hlsl"

#include "color.hlsl"
#include "fullscreen.hlsl"

float4 copy_ps(float4 position : SV_Position) : SV_Target {
    // Debug views can have another size than the target.
    uint2 size;
    image.GetDimensions(size.x, size.y);
    const float3 color = image[uint2(position.xy / constants.target_size * float2(size))].rgb;
    return float4(constants.is_srgb_target != 0 ? srgb_to_linear(color) : color, 1.0);
}
