// Baked light that reaches a surface. Shaders that include this file declare the bindings of indirect light in set 2.
#pragma once

#include "brdf.hlsl"
#include "cells.hlsl"
#include "surface.hlsl"

// Average light of one point, then its change along the three axes, for each color.
struct ProbeLight {
    float4 red;
    float4 green;
    float4 blue;
    float  outside; // Part that is light of the sky and the ground, because no volume covers it.
};

// Add the light outside of all volumes. A negative weight removes it.
void add_ambient(inout ProbeLight light, float weight) {
    const View   view    = get_view();
    const float3 average = (view.ambient_above + view.ambient_below) * (0.5 * weight);
    const float3 upward  = (view.ambient_above - view.ambient_below) * (0.5 * weight);
    light.red.xz += float2(average.r, upward.r);
    light.green.xz += float2(average.g, upward.g);
    light.blue.xz += float2(average.b, upward.b);
}

// One inside of a box, falling to zero at its border.
float get_box_weight(float3 local, float3 half_size, float blend_distance) {
    const float3 inside  = half_size - abs(local);
    const float  nearest = min(inside.x, min(inside.y, inside.z));
    return saturate(nearest / max(blend_distance, 1e-4));
}

// Blend the two most important volumes around a point. The rest is light of the environment.
ProbeLight get_probe_light(float3 position, float3 normal, uint3 cell) {
    ProbeLight result   = (ProbeLight)0;
    float      remaining = 1.0;
    if (light_info[0].volume_count > 0) {
        const float3 place      = position + normal * PROBE_OFFSET;
        const uint   first_word = get_first_cell_word(cell) + CELL_VOLUME_WORD;
        uint         count      = 0;
        for (uint word = 0; word < 2; ++word) {
            uint bits = view_cells[first_word + word];
            while (bits != 0 && count < 2 && remaining > 0.0) {
                const ProbeVolume volume = probe_volumes[word * 32 + firstbitlow(bits)];
                bits &= bits - 1;
                const float3 local  = mul(volume.local_from_world, float4(place, 1.0));
                const float  weight = min(get_box_weight(local, volume.half_size, volume.blend_distance), remaining);
                if (weight > 0.0) {
                    const float3 uvw = mul(volume.atlas_from_world, float4(place, 1.0));
                    result.red += probes_red.SampleLevel(linear_clamp, uvw, 0) * weight;
                    result.green += probes_green.SampleLevel(linear_clamp, uvw, 0) * weight;
                    result.blue += probes_blue.SampleLevel(linear_clamp, uvw, 0) * weight;
                    remaining -= weight;
                    ++count;
                }
            }
        }
    }

    result.outside = remaining;
    add_ambient(result, remaining);
    return result;
}

// Light on a surface from a smooth curve through the values, which never becomes negative. Made by Geomerics.
float evaluate_probe(float4 values, float3 normal) {
    const float  average = max(values.x, 0.0);
    const float3 change  = values.yzw * 0.5;
    const float  size    = length(change);
    if (average <= 0.0 || size <= average * 1e-4) {
        return average;
    }

    const float ratio    = min(size / average, 1.0);
    const float facing   = 0.5 + 0.5 * dot(change / size, normal);
    const float power    = 1.0 + 2.0 * ratio;
    const float constant = (1.0 - ratio) / (1.0 + ratio);
    return average * (constant + (1.0 - constant) * (power + 1.0) * pow(saturate(facing), power));
}

// Luminance of a white surface in nits.
float3 get_diffuse_light(ProbeLight light, float3 normal) {
    return float3(
        evaluate_probe(light.red, normal), evaluate_probe(light.green, normal), evaluate_probe(light.blue, normal));
}

float3 get_average_light(ProbeLight light) {
    return max(float3(light.red.x, light.green.x, light.blue.x), 0.0);
}

// Direction from the center of a room to the point of its walls that a ray hits.
float3 get_room_direction(ReflectionProbe probe, float3 position, float3 local, float3 direction) {
    const float3 along   = mul((float3x3)probe.local_from_world, direction);
    const float3 steps   = (probe.half_size - sign(along) * local) / max(abs(along), 1e-6);
    const float  nearest = min(steps.x, min(steps.y, steps.z));
    return position + direction * max(nearest, 0.0) - probe.position;
}

// Light that a surface with this roughness mirrors. Without a cubemap, light of the
// probes, or the sky outside of them.
float3 get_mirrored_light(ProbeLight light, float3 position, float3 normal, float3 to_viewer, float roughness, uint3 cell) {
    // Rough surfaces reflect mostly light from closer to their normal.
    const float3 mirrored  = reflect(-to_viewer, normal);
    const float3 direction = normalize(lerp(mirrored, normal, roughness * roughness * 0.5));
    float3       result    = 0.0;
    float        remaining = 1.0;
    if (light_info[0].reflection_count > 0) {
        const uint first_word = get_first_cell_word(cell) + CELL_REFLECTION_WORD;
        uint       count      = 0;
        for (uint word = 0; word < 2; ++word) {
            uint bits = view_cells[first_word + word];
            while (bits != 0 && count < 2 && remaining > 0.0) {
                const ReflectionProbe probe = reflection_probes[word * 32 + firstbitlow(bits)];
                bits &= bits - 1;
                const float3 local  = mul(probe.local_from_world, float4(position, 1.0));
                const float  weight = min(get_box_weight(local, probe.half_size, probe.blend_distance), remaining);
                if (weight > 0.0) {
                    const float3 place = get_room_direction(probe, position, local, direction);
                    result += reflection_cubemaps
                                  .SampleLevel(linear_clamp, float4(place, probe.cubemap), roughness * CUBEMAP_LAST_MIP)
                                  .rgb
                        * weight;
                    remaining -= weight;
                    ++count;
                }
            }
        }
    }

    // Cubemaps contain the light relative to the average, so they follow the light of the room.
    const float3 average = get_average_light(light);
    float3       missing = 0.0;
    if (remaining > 0.0) {
        float3 sky = 0.0;
        if (get_view().has_sky_cubemap != 0 && light.outside > 0.0) {
            sky = sky_cubemap.SampleLevel(linear_clamp, direction, roughness * SKY_LAST_MIP).rgb * light.outside;
            add_ambient(light, -light.outside);
        }

        missing = get_diffuse_light(light, direction) + sky;
    }

    return result * average + missing * remaining;
}

// Part of the mirrored light that reaches a corner, by Sebastien Lagarde.
float get_mirror_occlusion(float n_dot_v, float occlusion, float roughness) {
    return saturate(pow(n_dot_v + occlusion, exp2(-16.0 * roughness - 1.0)) - 1.0 + occlusion);
}

// Light toward the viewer that the surface spreads in all directions.
float3 spread_indirectly(Surface surface, Brdf brdf, float3 to_viewer, ProbeLight light) {
    const float  n_dot_v = saturate(dot(surface.normal, to_viewer));
    const float3 mirror  = get_environment_reflectance(brdf.specular, surface.roughness, n_dot_v);
    return brdf.diffuse * (1.0 - mirror) * get_diffuse_light(light, surface.normal) * surface.occlusion;
}

// Light toward the viewer that the surface mirrors, without reflections of the image.
float3 mirror_indirectly(
    Surface surface, Brdf brdf, float3 to_viewer, ProbeLight light, float3 position, uint3 cell) {
    const float  n_dot_v = saturate(dot(surface.normal, to_viewer));
    const float3 mirror  = get_environment_reflectance(brdf.specular, surface.roughness, n_dot_v);
    return mirror * get_mirrored_light(light, position, surface.normal, to_viewer, surface.roughness, cell)
        * get_mirror_occlusion(n_dot_v, surface.occlusion, surface.roughness);
}

float3 light_indirectly(Surface surface, Brdf brdf, float3 to_viewer, float3 position, float2 pixel) {
    const uint3      cell  = get_cell(pixel, position);
    const ProbeLight light = get_probe_light(position, surface.normal, cell);
    return spread_indirectly(surface, brdf, to_viewer, light)
        + mirror_indirectly(surface, brdf, to_viewer, light, position, cell);
}
