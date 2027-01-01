#include "motion_blur_cs.generated.hlsl"

#include "motion.hlsl"
#include "noise.hlsl"

static const uint PAIR_COUNT = 8;

// Surfaces closer together than this part of their distance cover each other only partly.
static const float DEPTH_RANGE = 0.05;

// Motion while the shutter is half open, in pixels of the image.
float2 get_half_motion(uint2 pixel, float pixel_depth) {
    const float2 whole  = get_pixel_motion(pixel, pixel_depth, motion[pixel].xy);
    const float2 result = whole * float2(constants.image_size) * constants.open_part * 0.5;
    const float  speed  = length(result);
    return result * min(1.0, constants.max_radius / max(speed, 1e-6));
}

uint2 get_surface_pixel(float2 uv) {
    const int2 size = int2(get_view().resolution);
    return uint2(clamp(int2((uv + get_view().jitter) * float2(size)), 0, size - 1));
}

// Each thread finds the strongest motion of a tile.
[numthreads(8, 8, 1)]
void measure_cs(uint2 tile : SV_DispatchThreadID) {
    if (any(tile >= constants.size)) {
        return;
    }

    const float2 scale  = get_view().resolution / float2(constants.image_size);
    const uint2  limit  = uint2(get_view().resolution);
    const uint2  first  = min(uint2(float2(tile * constants.tile_size) * scale), limit);
    const uint2  end    = min(uint2(ceil(float2((tile + 1) * constants.tile_size) * scale)), limit);
    float2       result = 0.0;

    // Every second pixel is enough, because neighbors nearly always belong to the same object.
    for (uint y = first.y; y < end.y; y += 2) {
        for (uint x = first.x; x < end.x; x += 2) {
            const float2 own = get_half_motion(uint2(x, y), depth[uint2(x, y)]);
            result           = dot(own, own) > dot(result, result) ? own : result;
        }
    }

    output[tile] = float4(result, 0.0, 0.0);
}

// Moving objects reach into the tiles around them.
[numthreads(8, 8, 1)]
void spread_cs(uint2 tile : SV_DispatchThreadID) {
    if (any(tile >= constants.size)) {
        return;
    }

    float2 result = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const float2 other = source[clamp(int2(tile) + int2(x, y), 0, int2(constants.size) - 1)].xy;
            result             = dot(other, other) > dot(result, result) ? other : result;
        }
    }

    output[tile] = float4(result, 0.0, 0.0);
}

// Reconstruction filter with pairs of samples by McGuire and Jimenez.
struct BlurSample {
    float3 color;
    float  distance; // Meters.
    float  radius;   // Half of its motion in pixels of the image.
    float  weight;
};

// How much of the color reaches the pixel, either because the sample moves over it, or because the pixel moves away.
BlurSample get_blur_sample(float2 uv, float reach, float own_distance, float own_radius) {
    const uint2 pixel       = get_surface_pixel(uv);
    const float pixel_depth = depth[pixel];
    BlurSample  result;
    result.color    = source.SampleLevel(linear_clamp, uv, 0).rgb;
    result.distance = get_view().near_distance / max(pixel_depth, 1e-7);
    result.radius   = length(get_half_motion(pixel, pixel_depth));

    const float nearest = min(result.distance, own_distance);
    const float behind  = saturate(0.5 + (result.distance - own_distance) / (nearest * DEPTH_RANGE));
    const float2 covers = saturate(1.0 + float2(own_radius, result.radius) - reach);
    result.weight       = behind * covers.x + (1.0 - behind) * covers.y;
    return result;
}

[numthreads(8, 8, 1)]
void blur_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    // Different tiles for neighboring pixels hide the borders of the tiles.
    const float  noise     = get_gradient_noise(float2(pixel));
    const float2 shift     = (float2(noise, get_gradient_noise(float2(pixel) + 47.0)) - 0.5) * 0.5;
    uint2        tile_count;
    tiles.GetDimensions(tile_count.x, tile_count.y);
    const float2 tile      = (float2(pixel) + 0.5) / float(constants.tile_size) + shift;
    const float2 strongest = tiles[uint2(clamp(tile, 0.0, float2(tile_count) - 1.0))].xy;
    const float4 center    = source[pixel];
    if (dot(strongest, strongest) < 0.25) {
        output[pixel] = center;
        return;
    }

    const float  near       = get_view().near_distance;
    const float2 pixel_size = 1.0 / float2(constants.size);
    const float2 uv         = (float2(pixel) + 0.5) * pixel_size;
    const uint2  surface    = get_surface_pixel(uv);
    const float  own_depth  = depth[surface];
    const float  own_radius = length(get_half_motion(surface, own_depth));
    const float  distance   = near / max(own_depth, 1e-7);
    float4       sum        = 0.0;
    for (uint i = 0; i < PAIR_COUNT; ++i) {
        const float2 offset = strongest * ((float(i) + noise) / PAIR_COUNT);
        const float  reach  = length(offset);
        BlurSample   first  = get_blur_sample(uv + offset * pixel_size, reach, distance, own_radius);
        BlurSample   second = get_blur_sample(uv - offset * pixel_size, reach, distance, own_radius);

        // Behind a moving border, nothing is known. The opposite side is the best guess.
        const bool2 is_hidden = bool2(first.distance > second.distance, second.radius > first.radius);
        first.weight          = all(is_hidden) ? second.weight : first.weight;
        second.weight         = any(is_hidden) ? second.weight : first.weight;
        sum += float4(first.color, 1.0) * first.weight + float4(second.color, 1.0) * second.weight;
    }

    sum /= 2.0 * PAIR_COUNT;
    output[pixel] = float4(sum.rgb + center.rgb * (1.0 - sum.a), center.a);
}
