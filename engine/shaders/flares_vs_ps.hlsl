#include "flares_vs_ps.generated.hlsl"

#include "bindless.hlsl"
#include "flares.hlsl"

struct SpriteVaryings {
    float4                 position : SV_Position;
    float2                 place : PLACE; // From -1 to 1, upward.
    nointerpolation float3 color : COLOR;
    nointerpolation uint   texture : TEXTURE;
};

SpriteVaryings sprite_vs(uint vertex : SV_VertexID, uint index : SV_InstanceID) {
    static const uint CORNERS[6] = {0, 1, 2, 2, 1, 3};

    const FlareSprite sprite = sprites[index];
    const float2      place  = float2(CORNERS[vertex] & 1, CORNERS[vertex] >> 1) * 2.0 - 1.0;
    const float2      uv     = sprite.center + place * sprite.size * float2(1.0, -1.0);
    const bool        is_lit = any(sprite.color > 0.0);

    SpriteVaryings output;
    output.position = is_lit ? float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0) : 0.0;
    output.place    = place;
    output.color    = sprite.color;
    output.texture  = sprite.texture;
    return output;
}

// Bright center and four thin rays. Their width is at least one pixel, so they do not flicker while they move.
float get_star(float2 place) {
    const float2 width = fwidth(place);
    const float2 side  = sqrt(sqrt(place * place + width * width));
    const float  rays = saturate(1.0 - side.x - side.y);
    const float  core = saturate(1.0 - length(place) * 4.0);
    return rays * rays + core * core;
}

float get_glow(float2 place) {
    const float strength = saturate(1.0 - dot(place, place));
    return strength * strength;
}

float4 sprite_ps(SpriteVaryings varyings) : SV_Target {
    float3 color = varyings.color;
    if (varyings.texture == SPRITE_STAR) {
        color *= get_star(varyings.place);
    } else if (varyings.texture == SPRITE_GLOW) {
        color *= get_glow(varyings.place);
    } else {
        const float2 uv    = varyings.place * float2(0.5, -0.5) + 0.5;
        const float4 image = sample_texture(varyings.texture & 0xFFFF, varyings.texture >> 16, uv, 0.0);
        color *= image.rgb * image.a;
    }

    return float4(color, 0.0);
}
