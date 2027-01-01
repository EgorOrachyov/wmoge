#include "debug_histogram_cs.generated.hlsl"

#include "exposure.hlsl"

static const float TOP = 0.7; // Part of the image above the bars.

[numthreads(8, 8, 1)]
void debug_histogram_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    const float2 uv     = (float2(pixel) + 0.5) / float2(constants.size);
    float3       result = color[pixel].rgb;
    if (uv.y > TOP) {
        uint highest = 1;
        for (uint i = 0; i < HISTOGRAM_SIZE; ++i) {
            highest = max(highest, histogram[i]);
        }

        const uint  bin    = min(uint(uv.x * HISTOGRAM_SIZE), HISTOGRAM_SIZE - 1);
        const float height = sqrt(float(histogram[bin]) / highest);
        const float ev     = lerp(HISTOGRAM_MIN, HISTOGRAM_MAX, uv.x);
        const float step   = (HISTOGRAM_MAX - HISTOGRAM_MIN) / constants.size.x * 1.5;
        const bool  is_bar = (1.0 - uv.y) / (1.0 - TOP) < height;
        result             = result * 0.3 + (is_bar ? 0.5 : 0.0);
        result             = ev < constants.min_ev || ev > constants.max_ev ? result * float3(1.0, 0.4, 0.4) : result;
        if (abs(ev - get_ev_from_exposure(exposure[0].exposure) - constants.compensation) < step) {
            result = float3(1.0, 0.8, 0.0);
        }
    }

    output[pixel] = float4(result, 1.0);
}
