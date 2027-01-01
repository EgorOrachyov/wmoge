// Cutout of passes that run no material graph.
#pragma once

#include "bindless.hlsl"
#include "scene.hlsl"

static const uint CUTOUT_TEXTURE_SLOT = 15;
static const uint CUTOUT_PARAMETER    = 63;

bool is_cut_out(uint material, float2 uv) {
    const uint texture = materials[material].textures[CUTOUT_TEXTURE_SLOT];
    return sample_texture(texture & 0xFFFF, texture >> 16, uv, get_view().mip_bias).a
           < materials[material].parameters[CUTOUT_PARAMETER];
}
