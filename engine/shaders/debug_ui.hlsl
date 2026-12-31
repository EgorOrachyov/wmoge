#include "debug_ui.generated.hlsl"
#include "debug_font.hlsl"

struct Varyings {
    float4 position : SV_Position;
    float2 cell : CELL; // Position inside the letter in font pixels.
    nointerpolation float4 color : COLOR;
    nointerpolation uint glyph : GLYPH;
};

float3 srgb_to_linear(float3 color) {
    return lerp(pow((color + 0.055) / 1.055, 2.4), color / 12.92, step(color, 0.04045));
}

// Draw six vertices for each quad. The render target converts back to sRGB.
Varyings debug_ui_vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    const uint2 corners[6] = {uint2(0, 0), uint2(0, 1), uint2(1, 0), uint2(1, 0), uint2(0, 1), uint2(1, 1)};

    const Quad   quad     = quads[instance];
    const float2 corner   = float2(corners[vertex]);
    const float2 position = float2(quad.position & 0xFFFF, quad.position >> 16);
    const float2 size     = float2(quad.size & 0xFFFF, quad.size >> 16);
    const float2 clip     = (position + corner * size) * constants.pixel_to_clip;
    const uint4  color    = (quad.color.xxxx >> uint4(0, 8, 16, 24)) & 0xFF;

    Varyings output;
    output.position = float4(clip.x - 1.0, 1.0 - clip.y, 0.0, 1.0);
    output.cell     = corner * float2(DEBUG_LETTER_SIZE);
    output.color    = float4(srgb_to_linear(float3(color.rgb) / 255.0), color.a / 255.0);
    output.glyph    = quad.glyph;
    return output;
}

float4 debug_ui_ps(Varyings input) : SV_Target {
    if (input.glyph != 0 && !debug_font_covers(input.glyph, min(uint2(input.cell), DEBUG_LETTER_SIZE - 1))) {
        discard;
    }

    return input.color;
}
