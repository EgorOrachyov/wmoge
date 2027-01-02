#include "flares_cs.generated.hlsl"

#include "color.hlsl"
#include "flares.hlsl"
#include "fog.hlsl"
#include "gbuffer.hlsl"

static const uint TILE_SIZE    = 16;
static const uint MAX_SPARKLES = 512; // Also in flare_pass_internal.hpp.

// Lights of this many pixels have their full strength.
static const float FULL_WEIGHT = 4.0;

// Larger surfaces look like windows and screens, not like lamps.
static const float2 LARGE_WEIGHTS = float2(600.0, 1000.0);

uint pack_color(float3 color) {
    const uint3 parts = uint3(round(saturate(color) * 255.0));
    return parts.x | (parts.y << 8) | (parts.z << 16);
}

float3 unpack_color(uint color) {
    return float3(color & 0xFF, (color >> 8) & 0xFF, (color >> 16) & 0xFF) / 255.0;
}

// Keep the hue, because the strength depends only on the size. Otherwise, sparkles would follow the exposure.
float3 get_hue(float3 color) {
    return color / max(max(color.r, max(color.g, color.b)), 1e-6);
}

// Each thread adds up the pixels of one tile.
[numthreads(8, 8, 1)]
void measure_cs(uint2 tile : SV_DispatchThreadID) {
    if (any(tile >= constants.tile_count)) {
        return;
    }

    const View view   = get_view();
    float3     color  = 0.0;
    float2     place  = 0.0;
    float      weight = 0.0;
    uint2      light_size; // FSR makes the image larger than the G-buffer.
    light.GetDimensions(light_size.x, light_size.y);
    for (uint i = 0; i < TILE_SIZE * TILE_SIZE; ++i) {
        const uint2 pixel = tile * TILE_SIZE + uint2(i % TILE_SIZE, i / TILE_SIZE);
        if (any(pixel >= constants.size)) {
            continue;
        }

        // Only the smoothed image is free from the offset of the camera.
        float2       uv       = (float2(pixel) + 0.5) * view.pixel_size;
        const float3 emission = gbuffer_light[uint2(uv * float2(light_size))].rgb / view.exposure;
        float        part     = 0.0;
        float3       source   = emission;
        if ((gbuffer_object[pixel] & OBJECT_SPARKLES) != 0) {
            part = smoothstep(0.0, 100.0, get_luminance(emission));
            uv -= view.jitter;
        } else if (constants.threshold > 0.0) {
            source = light[pixel].rgb / view.exposure;
            part   = smoothstep(constants.threshold, constants.threshold * 2.0, get_luminance(source));
        }

        if (part > 0.0) {
            const float distance = view.near_distance / max(depth[pixel], 1e-9);
            color += get_hue(source) * (part * get_fog((float2(pixel) + 0.5) * view.pixel_size, distance).transmittance);
        }

        place += uv * part;
        weight += part;
    }

    SparkleTile result;
    result.weighted_position                                = place;
    result.weight                                           = weight;
    result.color                                            = pack_color(color / max(weight, 1e-6));
    tiles[tile.x + tile.y * constants.tile_count.x] = result;
}

// A light can cover several tiles. The brightest one shows the sparkle for all tiles around it, so nothing jumps when
// the light moves from one to the next.
[numthreads(8, 8, 1)]
void select_cs(uint2 id : SV_DispatchThreadID) {
    const int2 count = int2(constants.tile_count);
    const int2 tile  = int2(id);
    if (any(tile >= count)) {
        return;
    }

    const int   index = tile.x + tile.y * count.x;
    const float own   = tiles[index].weight;
    if (own <= 0.0) {
        return;
    }

    float3 color  = 0.0;
    float2 place  = 0.0;
    float  weight = 0.0;
    for (int y = max(tile.y - 1, 0); y <= min(tile.y + 1, count.y - 1); ++y) {
        for (int x = max(tile.x - 1, 0); x <= min(tile.x + 1, count.x - 1); ++x) {
            const int         other_index = x + y * count.x;
            const SparkleTile other       = tiles[other_index];
            if (other.weight > own || (other.weight == own && other_index < index)) {
                return;
            }

            color += unpack_color(other.color) * other.weight;
            place += other.weighted_position;
            weight += other.weight;
        }
    }

    const float strength =
        saturate(weight / FULL_WEIGHT) * (1.0 - smoothstep(LARGE_WEIGHTS.x, LARGE_WEIGHTS.y, weight));
    if (strength <= 0.0) {
        return;
    }

    uint slot;
    InterlockedAdd(counter[0], 1, slot);
    if (slot < MAX_SPARKLES) {
        FlareSprite sprite;
        sprite.center                                   = place / weight;
        sprite.size                                     = float2(constants.width_scale, 1.0) * constants.sparkle_size * 0.5;
        sprite.color                                    = color / weight * (strength * constants.strength);
        sprite.texture                                  = constants.shape;
        sprites[constants.placed_sprite_count + slot] = sprite;
    }
}

// Part of the surroundings of a point that nothing covers.
float measure_visibility(float2 center, float distance) {
    static const uint  SAMPLE_COUNT = 16;
    static const float RADIUS       = 0.008; // Part of the image height
    const View         view         = get_view();
    float              visible      = 0.0;
    for (uint i = 0; i < SAMPLE_COUNT; ++i) {
        const float  angle = float(i) * 2.39996;
        const float2 shift = float2(cos(angle), sin(angle)) * sqrt((float(i) + 0.5) / SAMPLE_COUNT) * RADIUS;
        const float2 uv    = saturate(center + shift * float2(constants.width_scale, 1.0) + view.jitter);
        const float  found = depth[min(uint2(uv * float2(constants.size)), constants.size - 1)];

        // The point is often a little inside of its lamp.
        const float border = distance - max(0.1, distance * 0.01);
        visible += found * border <= view.near_distance ? 1.0 : 0.0;
    }

    return visible / SAMPLE_COUNT;
}

[numthreads(1, 1, 1)]
void place_cs(uint index : SV_DispatchThreadID) {
    const View        view   = get_view();
    const FlareSource source = sources[index];
    const float4      clip   = mul(view.clip_from_world, float4(source.position, 1.0));
    float2            center = 0.5;
    float             target = 0.0;
    if (clip.w > view.near_distance) {
        // Without depth behind the border, the flare has to disappear there.
        center              = get_uv(clip) - view.jitter;
        const float2 inside = smoothstep(0.0, 0.03, 0.5 - abs(center - 0.5));
        target              = inside.x * inside.y;
        if (target > 0.0) {
            target *= measure_visibility(center, clip.w) * get_fog(center + view.jitter, clip.w).transmittance;
        }
    }

    const FlareVisibility old = visibility[source.visibility_slot];
    FlareVisibility       state;
    state.frame = constants.frame;
    state.value = constants.is_cut == 0 && old.frame + 1 == constants.frame ? lerp(old.value, target, constants.blend)
                                                                            : target;
    visibility[source.visibility_slot] = state;
    for (uint i = source.first_element; i < source.first_element + source.element_count; ++i) {
        const GpuFlareElement element = elements[i];
        FlareSprite           sprite;
        sprite.center  = lerp(center, 0.5, element.position);
        sprite.size    = float2(constants.width_scale, 1.0) * element.size * 0.5;
        sprite.color   = source.color * element.tint * state.value;
        sprite.texture = element.texture;
        sprites[i]     = sprite;
    }
}

[numthreads(1, 1, 1)]
void finish_cs() {
    arguments[0] = 6;
    arguments[1] = constants.placed_sprite_count + min(counter[0], MAX_SPARKLES);
    arguments[2] = 0;
    arguments[3] = 0;
}
