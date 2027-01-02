// Shadows of the directional light and of point and spot lights.
#pragma once

#include "brdf.hlsl"
#include "noise.hlsl"
#include "scene.hlsl"

static const float GOLDEN_ANGLE = 2.39996323;

// Even points in a circle with the radius one.
float2 get_disk_sample(uint index, uint count, float rotation) {
    const float angle = float(index) * GOLDEN_ANGLE + rotation;
    return float2(cos(angle), sin(angle)) * sqrt((float(index) + 0.5) / float(count));
}

float get_shadow_rotation(float2 pixel) {
    return get_gradient_noise(uint2(pixel), light_info[0].noise_frame) * 2.0 * PI;
}

// Part of four texels that is not in front of the surface. Depth is reversed.
float compare_shadow(Texture2D<float> shadow_map, float2 uv, float size, float depth) {
    const float2 place  = uv * size - 0.5;
    const float2 weight = frac(place);
    const float4 depths = shadow_map.GatherRed(shadow_sampler, (floor(place) + 1.0) / size);
    const float4 lit    = step(depths, depth);
    return lerp(lerp(lit.w, lit.z, weight.x), lerp(lit.x, lit.y, weight.x), weight.y);
}

// Position in a tile from zero to one, and the depth.
float3 get_shadow_place(ShadowTile tile, float3 position) {
    const float4 clip = mul(tile.clip_from_world, float4(position, 1.0));
    return float3(get_uv(clip), clip.z / clip.w);
}

float sample_shadow(Texture2D<float> shadow_map, float size, ShadowTile tile, float3 place, float rotation) {
    const LightInfo info   = light_info[0];
    const float2    center = tile.offset + place.xy * tile.scale;
    const float2    low    = tile.offset + 1.0 / size;
    const float2    high   = tile.offset + tile.scale - 1.0 / size;
    float           result = 0.0;
    for (uint i = 0; i < info.sample_count; ++i) {
        const float2 offset = get_disk_sample(i, info.sample_count, rotation) * info.softness / size;
        result += compare_shadow(shadow_map, clamp(center + offset, low, high), size, place.z);
    }

    return result / float(info.sample_count);
}

// Move a position so far that a surface does not shade itself.
float3 apply_shadow_bias(float3 position, float3 normal, float3 to_light, float texel_size) {
    const float cosine = saturate(dot(normal, to_light));
    const float sine   = sqrt(1.0 - cosine * cosine);
    return position + (normal * sine + to_light * 0.5) * light_info[0].bias * texel_size;
}

// Return cascade_count if no cascade contains the position.
uint find_cascade(float3 position, out float3 place) {
    place = 0.0;
    uint cascade = 0;
    for (; cascade < light_info[0].cascade_count; ++cascade) {
        place = get_shadow_place(shadow_tiles[cascade], position);
        if (all(abs(place - 0.5) < float3(0.49, 0.49, 0.5))) {
            break;
        }
    }

    return cascade;
}

// Shadows end gently in the distance.
float fade_sun_shadow(float shadow, uint cascade, float3 place) {
    if (cascade + 1 < light_info[0].cascade_count) {
        return shadow;
    }

    const float2 border = abs(place.xy - 0.5) * 2.0;
    return lerp(shadow, 1.0, smoothstep(0.8, 0.98, max(border.x, border.y)));
}

// Air cannot shade itself, so it needs no bias.
float sample_air_shadow(Texture2D<float> shadow_map, float size, ShadowTile tile, float3 place) {
    const float2 low  = tile.offset + 1.0 / size;
    const float2 high = tile.offset + tile.scale - 1.0 / size;
    return compare_shadow(shadow_map, clamp(tile.offset + place.xy * tile.scale, low, high), size, place.z);
}

// Part of the sunlight that passes the clouds. The texture has the right values around the camera and repeats them
// farther away.
float get_cloud_shadow(float3 position) {
    const View  view   = get_view();
    const float height = view.cloud_height - position.y;
    if (view.cloud_shadow_scale <= 0.0 || height <= 0.0) {
        return 1.0;
    }

    uint2 size;
    cloud_shadow.GetDimensions(size.x, size.y);
    const float2 place  = position.xz + view.sun_direction.xz * (height / max(view.sun_direction.y, 0.05));
    const float2 texel  = frac(place * view.cloud_shadow_scale) * float2(size) - 0.5;
    const int2   low    = int2(floor(texel));
    const float2 part   = texel - float2(low);
    const uint2  first  = uint2(low + int2(size)) % size;
    const uint2  second = (first + 1) % size;
    return lerp(
        lerp(cloud_shadow[first], cloud_shadow[uint2(second.x, first.y)], part.x),
        lerp(cloud_shadow[uint2(first.x, second.y)], cloud_shadow[second], part.x),
        part.y);
}

float get_sun_shadow(float3 position, float3 normal, float2 pixel) {
    const LightInfo info = light_info[0];
    float3          place;
    const uint      cascade = find_cascade(position, place);
    if (cascade >= info.cascade_count) {
        return 1.0;
    }

    const ShadowTile tile = shadow_tiles[cascade];
    place = get_shadow_place(tile, apply_shadow_bias(position, normal, get_view().sun_direction, tile.texel_size));
    const float shadow =
        sample_shadow(shadow_cascades, info.cascades_size, tile, place, get_shadow_rotation(pixel));
    return fade_sun_shadow(shadow, cascade, place);
}

// Shadow of the sun in the air from a single sample.
float get_sun_shadow_in_air(float3 position) {
    float3     place;
    const uint cascade = find_cascade(position, place);
    if (cascade >= light_info[0].cascade_count) {
        return 1.0;
    }

    const float shadow =
        sample_air_shadow(shadow_cascades, light_info[0].cascades_size, shadow_tiles[cascade], place);
    return fade_sun_shadow(shadow, cascade, place);
}

// Side of a point light in the order +x, -x, +y, -y, +z, -z.
uint get_light_side(float3 from_light) {
    const float3 size = abs(from_light);
    if (size.x >= size.y && size.x >= size.z) {
        return from_light.x >= 0.0 ? 0 : 1;
    }

    return size.y >= size.z ? (from_light.y >= 0.0 ? 2 : 3) : (from_light.z >= 0.0 ? 4 : 5);
}

float get_light_shadow(Light light, float3 position, float3 normal, float3 to_light, float distance, float2 pixel) {
    const bool       is_spot  = (light.flags & LIGHT_SPOT) != 0;
    const float      texel    = shadow_tiles[light.first_tile].texel_size * distance;
    const float3     receiver = apply_shadow_bias(position, normal, to_light, texel);
    const uint       side     = is_spot ? 0 : get_light_side(receiver - light.position);
    const ShadowTile tile     = shadow_tiles[light.first_tile + side];
    return sample_shadow(
        shadow_atlas, light_info[0].atlas_size, tile, get_shadow_place(tile, receiver), get_shadow_rotation(pixel));
}

// Shadow of a point or spot light in the air from a single sample.
float get_light_shadow_in_air(Light light, float3 position) {
    const uint       side = (light.flags & LIGHT_SPOT) != 0 ? 0 : get_light_side(position - light.position);
    const ShadowTile tile = shadow_tiles[light.first_tile + side];
    return sample_air_shadow(shadow_atlas, light_info[0].atlas_size, tile, get_shadow_place(tile, position));
}
