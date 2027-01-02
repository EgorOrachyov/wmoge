// Light that lamps send through a point of the air toward the camera.
#pragma once

#include "fog_common.hlsl"
#include "lights.hlsl"

// Point of the air for which light is calculated.
struct AirPoint {
    float3 position;
    float3 direction; // Unit vector away from the camera.
    float  distance; // Meters along the view.
    float  size; // Meters. About half of a cell.
    float  anisotropy;
};

// Luminance per scattered part, in nits.
float3 scatter_light(FogInfo info, Light light, AirPoint air) {
    const float3 offset           = light.position - air.position;
    const float  distance_squared = dot(offset, offset);
    const float  distance         = sqrt(max(distance_squared, 1e-8));
    const float3 to_light         = offset / distance;

    // Otherwise, a cell beside the lamp would flash whenever its sample is very close.
    Light widened         = light;
    widened.source_radius = max(light.source_radius, air.size);
    float strength        = get_distance_falloff(widened, distance_squared) * light.fog_intensity;
    if ((light.flags & LIGHT_SPOT) != 0) {
        strength *= get_cone_falloff(light, to_light);
    }

    if (strength <= 0.0) {
        return 0.0;
    }

    if ((light.flags & LIGHT_HAS_SHADOW) != 0) {
        strength *= get_light_shadow_in_air(light, air.position);
    }

    float3 intensity = light.intensity * strength;
    if ((light.flags & LIGHT_HAS_PATTERN) != 0) {
        const float cell_height = get_view().resolution.y / info.grid_size.y;
        intensity *= get_light_pattern(light, to_light, distance, air.distance * cell_height);
    }

    return intensity * get_phase(air.anisotropy, dot(air.direction, to_light));
}

// Mask with the bits of a word that belong to fast lights, which come first.
uint get_fast_lights(uint word) {
    const uint count = light_info[0].fast_light_count;
    const uint first = word * 32;
    return count >= first + 32 ? 0xFFFFFFFF : count > first ? (1u << (count - first)) - 1 : 0;
}

// Add either the lights that the history contains or the fast ones.
float3 scatter_lights(FogInfo info, AirPoint air, float2 uv, bool is_fast) {
    float3 light = 0.0;
    if (light_info[0].light_count > 0) {
        const uint first_word = get_first_cell_word(get_cell(uv * get_view().resolution, air.position));
        for (uint word = 0; word < CELL_LIGHT_WORDS; ++word) {
            const uint fast = get_fast_lights(word);
            if (is_fast && fast == 0) {
                break;
            }

            uint bits = view_cells[first_word + word] & (is_fast ? fast : ~fast);
            while (bits != 0) {
                light += scatter_light(info, lights[word * 32 + firstbitlow(bits)], air);
                bits &= bits - 1;
            }
        }
    }

    return light;
}
