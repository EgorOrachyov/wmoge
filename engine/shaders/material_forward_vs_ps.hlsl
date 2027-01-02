#include "material_forward_vs_ps.generated.hlsl"

#include "indirect.hlsl"
#include "lights.hlsl"
#include "material_vertex.hlsl"

// Cooking replaces this file with the code of a material graph.
#include "engine_material.hlsl"

float3 light_surface(Surface surface, float3 position, float2 pixel) {
    const float3 to_viewer = normalize(get_view().camera_position - position);
    const Brdf   brdf      = make_surface_brdf(surface);
    return light_directly(surface, brdf, to_viewer, position, pixel)
        + light_indirectly(surface, brdf, to_viewer, position, pixel);
}

float4 forward_ps(MaterialVaryings varyings, bool is_front : SV_IsFrontFace) : SV_Target {
    const Surface surface = get_surface(make_surface_input(varyings, is_front));

#if SHADING == SHADING_UNLIT
    const float3 luminance = (surface.base_color + surface.emission) * get_light_group_color(varyings.instance);
#else
    const float3 luminance = light_surface(surface, varyings.world_position, varyings.position.xy)
        + surface.emission * get_light_group_color(varyings.instance);
#endif

    return float4(luminance * get_view().exposure, 1.0);
}
