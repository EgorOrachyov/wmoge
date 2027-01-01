// Surface of the engine material. Cooked materials replace this file with the code of their graph.
#pragma once

#include "surface.hlsl"

Surface get_surface(SurfaceInput input) {
    const float4 color = get_material_parameter4(input, 0) * input.color;

    Surface surface    = make_surface(input);
    surface.base_color = color.rgb;
    surface.opacity    = color.a;
    surface.emission   = get_material_parameter3(input, 4);
    surface.roughness  = get_material_parameter(input, 7);
    surface.metallic   = get_material_parameter(input, 8);
    surface.specular   = get_material_parameter(input, 9);
    return surface;
}
