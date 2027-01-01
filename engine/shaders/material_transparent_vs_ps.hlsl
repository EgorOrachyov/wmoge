#include "material_transparent_vs_ps.generated.hlsl"

#include "lights.hlsl"
#include "material_vertex.hlsl"

// Cooking replaces this file with the code of a material graph.
#include "engine_material.hlsl"

// The color is multiplied by the opacity. Additive states ignore the alpha channel.
struct TransparentOutput {
    float4 light : SV_Target0;
    float4 reactive : SV_Target1; // How much TAA should trust the new image. Blended like the light.
};

TransparentOutput transparent_ps(MaterialVaryings varyings, bool is_front : SV_IsFrontFace) {
    const Surface surface = get_surface(make_surface_input(varyings, is_front));

#if SHADING == SHADING_UNLIT
    const float3 luminance = surface.base_color + surface.emission;
#else
    const float3 luminance = light_surface(surface, varyings.world_position, varyings.position.xy) + surface.emission;
#endif

    TransparentOutput output;
    output.light    = float4(luminance * get_view().exposure * surface.opacity, surface.opacity);
    output.reactive = surface.opacity;
    return output;
}
