#include "fog_density_cs.generated.hlsl"

#include "cells.hlsl"
#include "fog_common.hlsl"

float get_corner_value(int3 corner) {
    uint state = uint(corner.x) * 1664525 + uint(corner.y) * 22695477 + uint(corner.z) * 1013904223;
    state      = ((state >> ((state >> 28) + 4)) ^ state) * 277803737;
    return float((state >> 22) ^ state) / 4294967295.0;
}

// Smooth random value between zero and one.
float get_air_noise(float3 position) {
    const float3 corner = floor(position);
    const float3 inside = position - corner;
    const float3 weight = inside * inside * (3.0 - 2.0 * inside);
    float        result = 0.0;
    for (uint i = 0; i < 8; ++i) {
        const uint3  side = uint3(i & 1, (i >> 1) & 1, i >> 2);
        const float3 part = lerp(1.0 - weight, weight, float3(side));
        result += get_corner_value(int3(corner) + int3(side)) * part.x * part.y * part.z;
    }

    return result;
}

// Change of the density with an average of one.
float get_noise_strength(FogVolume volume, float3 local) {
    if (volume.noise_amount <= 0.0) {
        return 1.0;
    }

    const float3 place = local * volume.noise_frequency - volume.noise_offset;
    const float  noise = get_air_noise(place) * 0.65 + get_air_noise(place * 2.0 + 17.0) * 0.35;
    return max(1.0 + (noise * 2.0 - 1.0) * 2.0 * volume.noise_amount, 0.0);
}

// One in the middle and zero outside.
float get_fog_weight(FogVolume volume, float3 local) {
    const float3 inside  = volume.half_size - abs(local);
    float        nearest = min(inside.x, min(inside.y, inside.z));
    if ((volume.flags & FOG_IS_SPHERE) != 0) {
        const float smallest = min(volume.half_size.x, min(volume.half_size.y, volume.half_size.z));
        nearest              = (1.0 - length(local / volume.half_size)) * smallest;
    }

    return saturate(nearest / max(volume.edge_falloff, 1e-3));
}

[numthreads(4, 4, 4)]
void fog_density_cs(uint3 cell : SV_DispatchThreadID) {
    const FogInfo info = fog_info[0];
    if (any(cell >= uint3(info.grid_size))) {
        return;
    }

    const float3 place    = (float3(cell) + get_fog_cell_offset(cell, constants.frame)) / info.grid_size;
    const float3 ray      = get_view_ray(place.xy);
    const float  distance = get_fog_distance(info, place.z);
    const float3 position = get_view().camera_position + ray * distance;

    const float is_near    = step(distance * length(ray), info.max_distance);
    float       density    = get_height_density(info, position.y) * is_near;
    float3      scattering = info.albedo * density;
    float3      light      = 0.0;
    float       anisotropy = info.anisotropy * density;
    if (light_info[0].fog_volume_count > 0) {
        // Large volumes come first, so a small one can add fog to a room that a large one has cleared.
        const uint first_word =
            get_first_cell_word(get_cell(place.xy * get_view().resolution, position)) + CELL_FOG_WORD;
        for (uint word = 0; word < 2; ++word) {
            uint bits = view_cells[first_word + word];
            while (bits != 0) {
                const FogVolume volume = fog_volumes[word * 32 + firstbitlow(bits)];
                bits &= bits - 1;
                const float3 local  = mul(volume.local_from_world, float4(position, 1.0));
                const float  weight = get_fog_weight(volume, local);
                if (weight <= 0.0) {
                    continue;
                }

                if ((volume.flags & FOG_REMOVES) != 0) {
                    density *= 1.0 - weight;
                    scattering *= 1.0 - weight;
                    light *= 1.0 - weight;
                    anisotropy *= 1.0 - weight;
                } else {
                    const float strength = weight * get_noise_strength(volume, local);
                    const float added    = volume.density * strength;
                    density += added;
                    scattering += volume.albedo * added;
                    light += volume.emission * strength;
                    anisotropy += volume.anisotropy * added;
                }
            }
        }
    }

    media[cell]    = float4(scattering, density);
    emission[cell] = float4(light, density > 0.0 ? anisotropy / density : 0.0);
}
