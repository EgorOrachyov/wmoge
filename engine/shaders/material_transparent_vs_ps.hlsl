#include "material_transparent_vs_ps.generated.hlsl"

#include "fog.hlsl"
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

// The color is multiplied by the opacity. Additive states ignore the alpha channel.
struct TransparentOutput {
    float4 light : SV_Target0;
    float4 reactive : SV_Target1; // How much TAA should trust the new image. Blended like the light.
};

TransparentOutput transparent_ps(MaterialVaryings varyings, bool is_front : SV_IsFrontFace) {
    const Surface surface = get_surface(make_surface_input(varyings, is_front));

#if SHADING == SHADING_UNLIT
    const float3 luminance = (surface.base_color + surface.emission) * get_light_group_color(varyings.instance);
#else
    const float3 luminance = light_surface(surface, varyings.world_position, varyings.position.xy)
        + surface.emission * get_light_group_color(varyings.instance);
#endif

    const float2 uv    = varyings.position.xy * get_view().pixel_size;
    const Fog    fog   = get_fog(uv, get_view_distance(varyings.world_position));
    float3       light = luminance * (get_view().exposure * fog.transmittance);
#if BLENDING == BLENDING_ALPHA
    // Additive surfaces do not hide the fog behind them, which is already in the image.
    light += fog.light;
#endif

    TransparentOutput output;
    output.light    = float4(light * surface.opacity, surface.opacity);
    output.reactive = surface.opacity;
    return output;
}
