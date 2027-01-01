// Light that reaches a surface.
#pragma once

#include "brdf.hlsl"
#include "surface.hlsl"

// Luminance toward the viewer from the directional and the ambient light, in nits.
float3 light_surface(Surface surface, float3 position) {
    const View   view      = get_view();
    const float3 to_viewer = normalize(view.camera_position - position);
    const Brdf   brdf      = make_brdf(surface.base_color, surface.metallic, surface.specular, surface.roughness);

    const float3 direct  = evaluate_brdf(brdf, surface.normal, to_viewer, view.sun_direction) * view.sun_illuminance;
    const float  n_dot_v = saturate(dot(surface.normal, to_viewer));
    const float3 mirror  = get_environment_reflectance(brdf.specular, surface.roughness, n_dot_v);
    const float3 ambient = (brdf.diffuse * (1.0 - mirror) + mirror) * view.ambient_luminance * surface.occlusion;
    return direct + ambient;
}
