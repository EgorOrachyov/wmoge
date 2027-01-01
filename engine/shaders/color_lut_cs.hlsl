#include "color_lut_cs.generated.hlsl"

#include "bindless.hlsl"
#include "color.hlsl"
#include "color_lut.hlsl"

// AgX by Troy Sobotka, with the fitted curve by Benjamin Wrensch. Bright colors lose saturation like on film.
float3 apply_agx(float3 color) {
    static const float3x3 INSET = {
        0.842479062253094, 0.0784335999999992, 0.0792237451477643,
        0.0423282422610123, 0.878468636469772, 0.0791661274605434,
        0.0423756549057051, 0.0784336, 0.879142973793104,
    };
    static const float3x3 OUTSET = {
        1.19687900512017, -0.0980208811401368, -0.0990297440797205,
        -0.0528968517574562, 1.15190312990417, -0.0989611768448433,
        -0.0529716355144438, -0.0980434501171241, 1.15107367264116,
    };
    static const float MIN_EV = -12.47393;
    static const float MAX_EV = 4.026069;

    const float3 x  = saturate((log2(max(mul(INSET, color), 1e-10)) - MIN_EV) / (MAX_EV - MIN_EV));
    const float3 x2 = x * x;
    const float3 x4 = x2 * x2;
    float3       y  = 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;

    y = pow(saturate(y), constants.contrast);
    y = lerp(get_luminance(y).xxx, y, constants.saturation);
    return linear_to_srgb(pow(saturate(mul(OUTSET, y)), 2.2));
}

// The texture contains the slices of a cube from left to right, blue grows with each slice and green downward.
float3 apply_color_table(float3 color, uint table) {
    if (table == 0) {
        return color;
    }

    uint2 size;
    g_textures[table].GetDimensions(size.x, size.y);
    if (size.x != size.y * size.y) {
        return color; // Not loaded yet.
    }

    const float  count = float(size.y);
    const float3 texel = color * (count - 1.0);
    const float  slice = min(floor(texel.b), count - 2.0);
    const float2 uv    = (texel.rg + 0.5) / float2(size);
    const float  step  = 1.0 / count;
    const float3 low =
        sample_texture_level(table, constants.color_table_sampler, uv + float2(slice * step, 0.0), 0)
            .rgb;
    const float3 high =
        sample_texture_level(
            table, constants.color_table_sampler, uv + float2((slice + 1.0) * step, 0.0), 0)
            .rgb;
    return lerp(low, high, texel.b - slice);
}

[numthreads(4, 4, 4)]
void color_lut_cs(uint3 texel : SV_DispatchThreadID) {
    const float3 color = apply_agx(get_lut_color(texel));
    float3       result = apply_color_table(color, constants.color_table);
    if (constants.other_weight > 0.0) {
        result = lerp(result, apply_color_table(color, constants.other_table), constants.other_weight);
    }

    output[texel] = float4(result, 1.0);
}
