// Light that reaches a surface.
#pragma once

#include "brdf.hlsl"
#include "surface.hlsl"

// Luminance toward the viewer in nits.
float3 light_directly(Surface surface, Brdf brdf, float3 to_viewer) {
    return evaluate_brdf(brdf, surface.normal, to_viewer, get_view().sun_direction) * get_view().sun_illuminance;
}

float3 light_indirectly(Surface surface, Brdf brdf, float3 to_viewer) {
    const float  n_dot_v = saturate(dot(surface.normal, to_viewer));
    const float3 mirror  = get_environment_reflectance(brdf.specular, surface.roughness, n_dot_v);
    return (brdf.diffuse * (1.0 - mirror) + mirror) * get_view().ambient_luminance * surface.occlusion;
}

Brdf make_surface_brdf(Surface surface) {
    return make_brdf(surface.base_color, surface.metallic, surface.specular, surface.roughness);
}

float3 light_surface(Surface surface, float3 position) {
    const float3 to_viewer = normalize(get_view().camera_position - position);
    const Brdf   brdf      = make_surface_brdf(surface);
    return light_directly(surface, brdf, to_viewer) + light_indirectly(surface, brdf, to_viewer);
}
