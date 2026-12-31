#include "bindless.hlsl"
#include "fullscreen.hlsl"
#include "sample.generated.hlsl"

#ifdef CURVE
float4 draw_ps(float4 position : SV_Position) : SV_Target {
    float4 result = color.Load(int3(position.xy, 0)) * lights[constants.count].color;
#if CURVE == CURVE_AGX_PUNCHY
    result *= constants.weights[1].y;
#elif CURVE == CURVE_ACES
    result += color.SampleLevel(filtered, position.xy, 0.0f);
#endif
#if FAST_PATH
    result.a = 1.0f;
#endif
    return result;
}
#endif

[numthreads(8, 4, 1)]
void update_cs(uint3 id : SV_DispatchThreadID) {
    const float3 position = mul(constants.view, float4(id, 1.0f));
    result[id.xy]         = sample_texture_level(constants.texture, constants.sampler_index, position.xy, 0.0f);
    bytes.Store(0, constants.bias);
}
