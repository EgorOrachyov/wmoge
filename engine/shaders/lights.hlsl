// Light that reaches a surface. The bindings of the lights belong to the common set.
#pragma once

#include "brdf.hlsl"
#include "cells.hlsl"
#include "shadows.hlsl"
#include "surface.hlsl"

// Strength at a distance, in parts of the light at one meter. It ends at the range of the light.
float get_distance_falloff(Light light, float distance_squared) {
    const float ratio  = distance_squared / (light.range * light.range);
    const float window = saturate(1.0 - ratio * ratio);
    return window * window / max(distance_squared, max(light.source_radius * light.source_radius, 1e-4));
}

float get_cone_falloff(Light light, float3 to_light) {
    const float strength = saturate(dot(light.direction, -to_light) * light.cone_scale + light.cone_offset);
    return strength * strength;
}

// Color of the pattern in the beam of a spot light.
float3 get_light_pattern(Light light, float3 to_light, float distance, float view_distance) {
    const uint   texture   = light.pattern & 0xFFFF;
    const float3 direction = -to_light;
    const float  along     = max(dot(direction, light.direction), 1e-3);
    const float2 place     = float2(dot(direction, light.right), -dot(direction, light.up)) / along;

    // Use the mip in which one texel covers about one pixel.
    uint width, height;
    g_textures[NonUniformResourceIndex(texture)].GetDimensions(width, height);
    const float pixel = view_distance * get_view().pixel_size.y;
    const float texel = 2.0 * distance * along / (light.pattern_scale * float(max(width, height)));
    return sample_texture_level(
               texture,
               light.pattern >> 16,
               place * light.pattern_scale * 0.5 + 0.5,
               max(log2(pixel / texel) + get_view().mip_bias, 0.0))
        .rgb;
}

// Luminance toward the viewer from one light in nits.
float3 light_from(Light light, Surface surface, Brdf brdf, float3 to_viewer, float3 position, float2 pixel) {
    const float3 offset           = light.position - position;
    const float  distance_squared = dot(offset, offset);
    const float  distance         = sqrt(max(distance_squared, 1e-8));
    const float3 to_light         = offset / distance;
    float        strength         = get_distance_falloff(light, distance_squared);
    if ((light.flags & LIGHT_SPOT) != 0) {
        strength *= get_cone_falloff(light, to_light);
    }

    if (strength <= 0.0 || dot(surface.normal, to_light) <= 0.0) {
        return 0.0;
    }

    if ((light.flags & LIGHT_HAS_SHADOW) != 0) {
        strength *= get_light_shadow(light, position, surface.normal, to_light, distance, pixel);
    }

    float3 intensity = light.intensity * strength;
    if ((light.flags & LIGHT_HAS_PATTERN) != 0) {
        intensity *= get_light_pattern(light, to_light, distance, get_view_distance(position));
    }

    // A large source makes the highlight wider and weaker.
    Brdf widened  = brdf;
    widened.alpha = saturate(brdf.alpha + light.source_radius / (2.0 * distance));
    return evaluate_brdf(widened, surface.normal, to_viewer, to_light) * intensity;
}

// Luminance toward the viewer in nits. `pixel` is the position in the image.
float3 light_directly(Surface surface, Brdf brdf, float3 to_viewer, float3 position, float2 pixel) {
    const View view  = get_view();
    float3     light = evaluate_brdf(brdf, surface.normal, to_viewer, view.sun_direction) * view.sun_illuminance;
    if (any(light > 0.0)) {
        light *= get_sun_shadow(position, surface.normal, pixel);
    }

    if (light_info[0].light_count > 0) {
        const uint first_word = get_first_cell_word(get_cell(pixel, position));
        for (uint word = 0; word < CELL_WORDS; ++word) {
            uint bits = view_cells[first_word + word];
            while (bits != 0) {
                const uint bit = firstbitlow(bits);
                bits &= bits - 1;
                light += light_from(lights[word * 32 + bit], surface, brdf, to_viewer, position, pixel);
            }
        }
    }

    return light;
}

float3 light_indirectly(Surface surface, Brdf brdf, float3 to_viewer) {
    const float  n_dot_v = saturate(dot(surface.normal, to_viewer));
    const float3 mirror  = get_environment_reflectance(brdf.specular, surface.roughness, n_dot_v);
    return (brdf.diffuse * (1.0 - mirror) + mirror) * get_view().ambient_luminance * surface.occlusion;
}

Brdf make_surface_brdf(Surface surface) {
    return make_brdf(surface.base_color, surface.metallic, surface.specular, surface.roughness);
}

float3 light_surface(Surface surface, float3 position, float2 pixel) {
    const float3 to_viewer = normalize(get_view().camera_position - position);
    const Brdf   brdf      = make_surface_brdf(surface);
    return light_directly(surface, brdf, to_viewer, position, pixel) + light_indirectly(surface, brdf, to_viewer);
}
