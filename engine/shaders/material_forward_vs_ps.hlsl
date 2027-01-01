#include "material_forward_vs_ps.generated.hlsl"

#include "lights.hlsl"
#include "material_vertex.hlsl"

// Cooking replaces this file with the code of a material graph.
#include "engine_material.hlsl"

float4 forward_ps(MaterialVaryings varyings, bool is_front : SV_IsFrontFace) : SV_Target {
    const Surface surface = get_surface(make_surface_input(varyings, is_front));

#if SHADING == SHADING_UNLIT
    const float3 luminance = surface.base_color + surface.emission;
#else
    const float3 luminance = light_surface(surface, varyings.world_position, varyings.position.xy) + surface.emission;
#endif

    return float4(luminance * get_view().exposure, 1.0);
}
