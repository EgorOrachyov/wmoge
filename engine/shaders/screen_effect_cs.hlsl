#include "engine_screen_effect.hlsl"

[numthreads(8, 8, 1)]
void screen_effect_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    ScreenInput input;
    input.uv     = (float2(pixel) + 0.5) / float2(constants.size);
    input.aspect = float(constants.size.x) / float(constants.size.y);
    input.time   = get_view().time;

    const float4 old   = image[pixel];
    const float3 color = max(evaluate_screen_effect(input), 0.0);
    output[pixel]      = float4(lerp(old.rgb, color, constants.strength), old.a);
}
