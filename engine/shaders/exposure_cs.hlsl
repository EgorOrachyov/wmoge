#include "exposure_cs.generated.hlsl"

#include "color.hlsl"
#include "exposure.hlsl"
#include "scene.hlsl"

groupshared uint g_counts[HISTOGRAM_SIZE];

// Every second pixel in both directions is enough.
[numthreads(16, 16, 1)]
void count_cs(uint2 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
    if (index < HISTOGRAM_SIZE) {
        g_counts[index] = 0;
    }

    GroupMemoryBarrierWithGroupSync();
    const uint2 pixel = id * 2;
    if (all(pixel < constants.size)) {
        const float ev   = get_ev_from_luminance(get_luminance(image[pixel].rgb) / get_view().exposure);
        const float part = saturate((ev - HISTOGRAM_MIN) / (HISTOGRAM_MAX - HISTOGRAM_MIN));
        InterlockedAdd(g_counts[min(uint(part * HISTOGRAM_SIZE), HISTOGRAM_SIZE - 1)], 1);
    }

    GroupMemoryBarrierWithGroupSync();
    if (index < HISTOGRAM_SIZE) {
        InterlockedAdd(histogram[index], g_counts[index]);
    }
}

// Average EV100 without the darkest and brightest pixels.
float measure() {
    uint total = 0;
    for (uint i = 0; i < HISTOGRAM_SIZE; ++i) {
        total += histogram[i];
    }

    const float first = total * constants.low_part;
    const float last  = total * constants.high_part;
    float       start = 0.0;
    float       sum   = 0.0;
    float       count = 0.0;
    for (uint bin = 0; bin < HISTOGRAM_SIZE; ++bin) {
        const float end  = start + histogram[bin];
        const float used = max(min(end, last) - max(start, first), 0.0);
        sum += used * (bin + 0.5);
        count += used;
        start = end;
    }

    return lerp(HISTOGRAM_MIN, HISTOGRAM_MAX, sum / max(count, 1e-3) / HISTOGRAM_SIZE);
}

[numthreads(1, 1, 1)]
void adapt_cs() {
    const float exposure = get_view().exposure;
    const float current  = get_ev_from_exposure(exposure) + constants.compensation;
    const float target   = clamp(measure(), constants.min_ev, constants.max_ev);
    const float next     = current + clamp(target - current, -constants.max_fall, constants.max_rise);

    ExposureState result;
    result.exposure          = get_exposure_from_ev(next - constants.compensation);
    result.previous_exposure = exposure;
    state[0]                 = result;
}
