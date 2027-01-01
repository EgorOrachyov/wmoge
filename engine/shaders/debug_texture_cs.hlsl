#include "debug_texture_cs.generated.hlsl"

#include "color.hlsl"

static const uint CHANNEL_COLOR = 0;

[numthreads(8, 8, 1)]
void debug_texture_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    uint2 image_size;
    uint  mip_count;
    image.GetDimensions(constants.mip, image_size.x, image_size.y, mip_count);
    const uint2  position = min(uint2((float2(pixel) + 0.5) / constants.size * image_size), image_size - 1);
    const float4 texel    = image.Load(int3(position, constants.mip));
    const float3 value    = constants.channel == CHANNEL_COLOR ? texel.rgb : texel[constants.channel - 1].xxx;
    const float3 scaled   = (value - constants.minimum) / max(constants.maximum - constants.minimum, 1e-6);
    output[pixel]         = float4(linear_to_srgb(scaled), 1.0);
}
