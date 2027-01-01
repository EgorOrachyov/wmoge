#include "tonemap_cs.generated.hlsl"

#include "bindless.hlsl"
#include "color.hlsl"
#include "color_lut.hlsl"
#include "filter.hlsl"
#include "noise.hlsl"

float3 read_light(float2 uv, uint2 pixel, float2 size) {
    if (all(uint2(size) == constants.size)) {
        return light[pixel].rgb;
    }

    // Averages up to 2 x 2 pixels of a larger image.
    if (size.x > float(constants.size.x)) {
        return light.SampleLevel(linear_clamp, uv, 0).rgb;
    }

    // The sharp filter must not invent colors, which shows as dark or bright lines along edges.
    const float4 reds   = light.GatherRed(linear_clamp, uv);
    const float4 greens = light.GatherGreen(linear_clamp, uv);
    const float4 blues  = light.GatherBlue(linear_clamp, uv);
    const float3 low    = float3(
        min(min(reds.x, reds.y), min(reds.z, reds.w)),
        min(min(greens.x, greens.y), min(greens.z, greens.w)),
        min(min(blues.x, blues.y), min(blues.z, blues.w)));
    const float3 high = float3(
        max(max(reds.x, reds.y), max(reds.z, reds.w)),
        max(max(greens.x, greens.y), max(greens.z, greens.w)),
        max(max(blues.x, blues.y), max(blues.z, blues.w)));
    return clamp(sample_sharp(light, linear_clamp, uv, size).rgb, low, high);
}

float3 get_light(float2 uv, uint2 pixel, float2 size) {
    float3 color = read_light(uv, pixel, size);
    if (constants.chromatic_aberration > 0.0) {
        const float2 center = uv - 0.5;
        const float2 shift  = center * dot(center, center) * 2.0 * constants.chromatic_aberration;
        color.r             = light.SampleLevel(linear_clamp, uv + shift, 0).r;
        color.b             = light.SampleLevel(linear_clamp, uv - shift, 0).b;
    }

    return color;
}

[numthreads(8, 8, 1)]
void tonemap_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    float2 size;
    light.GetDimensions(size.x, size.y);
    const float2 uv    = (float2(pixel) + 0.5) / float2(constants.size);
    float3       color = get_light(uv, pixel, size);

    const float3 glow = bloom.SampleLevel(linear_clamp, uv, 0).rgb;
    color             = lerp(color, glow, constants.bloom_strength);
    if (constants.dirt_strength > 0.0) {
        color += glow * sample_texture_level(constants.dirt_texture, constants.dirt_sampler, uv, 0).rgb
                 * constants.dirt_strength;
    }

    const float2 center = (uv - 0.5) * 2.0;
    color *= 1.0 - constants.vignette * smoothstep(0.0, 1.0, dot(center, center) * 0.5);

    // The image was made with the exposure of the last frame.
    color *= exposure[0].exposure / exposure[0].previous_exposure;
    color += flares.SampleLevel(linear_clamp, uv, 0).rgb;
    color = color_lut.SampleLevel(linear_clamp, get_lut_coordinate(color), 0).rgb;

    // Grain is strongest between black and white.
    const float brightness = get_luminance(color);
    const float grain      = get_white_noise(pixel, constants.grain_seed) - 0.5;
    color += grain * constants.film_grain * 4.0 * brightness * (1.0 - brightness);

    // Hides steps between the 256 values of common displays.
    color += (get_gradient_noise(float2(pixel)) - 0.5) / 255.0;
    output[pixel] = float4(saturate(color), 1.0);
}
