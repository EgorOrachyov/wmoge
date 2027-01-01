#include "taa_cs.generated.hlsl"

#include "color.hlsl"
#include "filter.hlsl"
#include "taa.hlsl"

// Limits the weight of very bright pixels, which would flicker otherwise.
float3 compress(float3 color) {
    return color / (1.0 + max(color.r, max(color.g, color.b)));
}

float3 expand(float3 color) {
    return color / max(1.0 - max(color.r, max(color.g, color.b)), 1e-3);
}

// Move a color into the box around the average of the neighbors.
float3 clip_to_neighbors(float3 color, float3 average, float3 extent) {
    const float3 offset = color - average;
    const float3 parts  = abs(offset) / max(extent, 1e-5);
    return average + offset / max(max(parts.x, max(parts.y, parts.z)), 1.0);
}

[numthreads(8, 8, 1)]
void taa_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (any(pixel >= uint2(view.resolution))) {
        return;
    }

    // The offset decides how much each neighbor shows of this pixel.
    const float2 offset      = view.jitter * view.resolution;
    const int2   last        = int2(view.resolution) - 1;
    float3       current     = 0.0;
    float3       average     = 0.0;
    float3       square      = 0.0;
    float        weight_sum  = 0.0;
    float        reactive    = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const uint2  neighbor = clamp(int2(pixel) + int2(x, y), 0, last);
            const float3 color    = rgb_to_ycocg(compress(max(light[neighbor].rgb, 0.0)));
            const float2 distance = float2(x, y) - offset;
            const float  weight   = exp(-2.29 * dot(distance, distance));
            current += color * weight;
            weight_sum += weight;
            average += color / 9.0;
            square += color * color / 9.0;
            reactive =
                max(reactive, reactive_mask.SampleLevel(linear_clamp, (float2(neighbor) + 0.5) * view.pixel_size, 0));
        }
    }

    current /= weight_sum;
    const HistoryPosition position = find_history(pixel, depth, motion, history, linear_clamp);
    float3                result   = current;
    if (constants.has_history != 0 && position.is_valid) {
        const float3 old = sample_sharp(history, linear_clamp, position.uv, view.resolution).rgb;
        const float3 old_color =
            rgb_to_ycocg(compress(max(old, 0.0) * (view.exposure / view.previous_exposure)));
        const float3 deviation = sqrt(max(square - average * average, 0.0));
        const float3 clipped   = clip_to_neighbors(old_color, average, deviation * constants.range);
        result = lerp(clipped, current, max(constants.blend, reactive * constants.reactive));
    }

    output[pixel] = float4(expand(max(ycocg_to_rgb(result), 0.0)), depth[pixel]);
}
