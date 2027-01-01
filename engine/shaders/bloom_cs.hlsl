#include "bloom_cs.generated.hlsl"

#include "color.hlsl"

float3 read(float2 uv, float2 offset, float2 texel) {
    return source.SampleLevel(linear_clamp, uv + offset * texel, 0).rgb;
}

// Average of a block. In the first image, single bright pixels count less, because they would flicker.
float3 average(float3 a, float3 b, float3 c, float3 d) {
    if (constants.is_first == 0) {
        return (a + b + c + d) * 0.25;
    }

    const float4 weights = 1.0 / (1.0 + float4(get_luminance(a), get_luminance(b), get_luminance(c), get_luminance(d)));
    return (a * weights.x + b * weights.y + c * weights.z + d * weights.w) / dot(weights, 1.0);
}

// 13 samples in five overlapping blocks by Jorge Jimenez.
[numthreads(8, 8, 1)]
void reduce_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    uint2 source_size;
    source.GetDimensions(source_size.x, source_size.y);
    const float2 texel = 1.0 / float2(source_size);
    const float2 uv    = (float2(pixel) + 0.5) / float2(constants.size);

    const float3 a = read(uv, float2(-2, -2), texel);
    const float3 b = read(uv, float2(0, -2), texel);
    const float3 c = read(uv, float2(2, -2), texel);
    const float3 d = read(uv, float2(-2, 0), texel);
    const float3 e = read(uv, float2(0, 0), texel);
    const float3 f = read(uv, float2(2, 0), texel);
    const float3 g = read(uv, float2(-2, 2), texel);
    const float3 h = read(uv, float2(0, 2), texel);
    const float3 i = read(uv, float2(2, 2), texel);
    const float3 j = read(uv, float2(-1, -1), texel);
    const float3 k = read(uv, float2(1, -1), texel);
    const float3 l = read(uv, float2(-1, 1), texel);
    const float3 m = read(uv, float2(1, 1), texel);

    float3 color = average(j, k, l, m) * 0.5;
    color += (average(a, b, d, e) + average(b, c, e, f) + average(d, e, g, h) + average(e, f, h, i)) * 0.125;
    output[pixel] = float4(max(color, 0.0), 1.0);
}

[numthreads(8, 8, 1)]
void enlarge_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    uint2 wider_size;
    wider.GetDimensions(wider_size.x, wider_size.y);
    const float2 texel = 1.0 / float2(wider_size);
    const float2 uv    = (float2(pixel) + 0.5) / float2(constants.size);

    float3 sum = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const float weight = (2 - abs(x)) * (2 - abs(y)) / 16.0;
            sum += wider.SampleLevel(linear_clamp, uv + float2(x, y) * texel, 0).rgb * weight;
        }
    }

    output[pixel] = float4(lerp(source[pixel].rgb, sum, constants.radius), 1.0);
}
