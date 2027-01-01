// Effect that changes nothing. Cooked screen effects replace this file with the code of their graph.
#pragma once

#include "screen_effect.hlsl"

float3 evaluate_screen_effect(ScreenInput input) {
    return sample_image(input.uv);
}
