// Surface of the engine material. Cooked materials replace this file with the code of their graph.
#pragma once

#include "surface.hlsl"

Surface get_surface(SurfaceInput input) {
    const float4 color  = get_material_parameter4(input, 0) * input.color * sample_material_texture(input, 0, input.uv);
    const float2 normal = sample_material_texture(input, 1, input.uv).xy;
    const float3 mask   = sample_material_texture(input, 2, input.uv).rgb;

    Surface surface    = make_surface(input);
    surface.base_color = color.rgb;
    surface.opacity    = color.a;
    surface.normal     = apply_normal_map(input, normal, get_material_parameter(input, 10));
    surface.emission   = get_material_parameter3(input, 4) * sample_material_texture(input, 3, input.uv).rgb;
    surface.occlusion  = mask.r;
    surface.roughness  = get_material_parameter(input, 7) * mask.g;
    surface.metallic   = get_material_parameter(input, 8) * mask.b;
    surface.specular   = get_material_parameter(input, 9);
    return surface;
}
