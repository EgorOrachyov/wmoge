#include "view_cells_cs.generated.hlsl"

#include "cells.hlsl"
#include "lights.hlsl"

struct CellBounds {
    float3 center; // World space.
    float  radius;
    float3 minimum; // View space.
    float3 maximum;
};

// Direction in view space through a point of the image, with a distance of one meter along the view.
float3 get_view_ray(float2 uv) {
    const float3 position = get_world_position(uv, 1.0);
    const float3 result   = mul(get_view().view_from_world, float4(position, 1.0));
    return result / -result.z;
}

CellBounds get_cell_bounds(uint3 cell) {
    const float2 size  = 1.0 / float2(CELL_COUNT.xy);
    const float3 first = get_view_ray(float2(cell.xy) * size);
    const float3 last  = get_view_ray(float2(cell.xy + 1) * size);
    const float  begin = get_cell_slice_begin(cell.z);
    const float  end   = cell.z + 1 < CELL_COUNT.z ? get_cell_slice_begin(cell.z + 1) : 1e5;

    CellBounds bounds;
    bounds.minimum = min(min(first * begin, last * begin), min(first * end, last * end));
    bounds.maximum = max(max(first * begin, last * begin), max(first * end, last * end));

    // The view has no scale, so its transposed rotation leads back to the world.
    const float3   center      = (bounds.minimum + bounds.maximum) * 0.5;
    const float3x4 view        = get_view().view_from_world;
    const float3   translation = float3(view[0].w, view[1].w, view[2].w);
    bounds.center              = mul(center - translation, (float3x3)view);
    bounds.radius              = length(bounds.maximum - bounds.minimum) * 0.5;
    return bounds;
}

bool reaches(Light light, CellBounds cell) {
    const float3 position = mul(get_view().view_from_world, float4(light.position, 1.0));
    const float3 nearest  = clamp(position, cell.minimum, cell.maximum) - position;
    if (dot(nearest, nearest) > light.range * light.range) {
        return false;
    }

    if ((light.flags & LIGHT_SPOT) == 0) {
        return true;
    }

    // Distance between the bounds of the cell and the cone.
    const float  cosine      = -light.cone_offset / light.cone_scale;
    const float  sine        = sqrt(saturate(1.0 - cosine * cosine));
    const float3 to_cell     = cell.center - light.position;
    const float  along       = dot(to_cell, light.direction);
    const float  across      = sqrt(max(dot(to_cell, to_cell) - along * along, 0.0));
    const float  from_border = cosine * across - sine * along;
    return from_border <= cell.radius && along >= -cell.radius && along <= light.range + cell.radius;
}

bool touches(float3x4 local_from_world, float3 half_size, CellBounds cell) {
    const float3 center = mul(local_from_world, float4(cell.center, 1.0));
    const float3 beyond = max(abs(center) - half_size, 0.0);
    return dot(beyond, beyond) <= cell.radius * cell.radius;
}

[numthreads(4, 4, 4)]
void view_cells_cs(uint3 cell : SV_DispatchThreadID) {
    if (any(cell >= CELL_COUNT)) {
        return;
    }

    const CellBounds bounds     = get_cell_bounds(cell);
    const LightInfo  info       = light_info[0];
    const uint       first_word = get_first_cell_word(cell);
    uint             word       = 0;
    for (; word < CELL_LIGHT_WORDS; ++word) {
        const uint end  = min((word + 1) * 32, info.light_count);
        uint       bits = 0;
        for (uint i = word * 32; i < end; ++i) {
            bits |= reaches(lights[i], bounds) ? 1u << (i % 32) : 0;
        }

        cells[first_word + word] = bits;
    }

    for (word = 0; word < 2; ++word) {
        const uint volume_end     = min((word + 1) * 32, info.volume_count);
        const uint reflection_end = min((word + 1) * 32, info.reflection_count);
        const uint fog_end        = min((word + 1) * 32, info.fog_volume_count);
        uint3      bits           = 0;
        for (uint i = word * 32; i < volume_end; ++i) {
            const ProbeVolume volume = probe_volumes[i];
            bits.x |= touches(volume.local_from_world, volume.half_size + PROBE_OFFSET, bounds) ? 1u << (i % 32) : 0;
        }

        for (uint k = word * 32; k < reflection_end; ++k) {
            const ReflectionProbe probe = reflection_probes[k];
            bits.y |= touches(probe.local_from_world, probe.half_size, bounds) ? 1u << (k % 32) : 0;
        }

        for (uint n = word * 32; n < fog_end; ++n) {
            const FogVolume volume = fog_volumes[n];
            bits.z |= touches(volume.local_from_world, volume.half_size, bounds) ? 1u << (n % 32) : 0;
        }

        cells[first_word + CELL_VOLUME_WORD + word]     = bits.x;
        cells[first_word + CELL_REFLECTION_WORD + word] = bits.y;
        cells[first_word + CELL_FOG_WORD + word]        = bits.z;
    }
}
