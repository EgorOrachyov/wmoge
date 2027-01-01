#include "depth_of_field_cs.generated.hlsl"

#include "focus.hlsl"
#include "scene.hlsl"

static const uint  SAMPLE_COUNT = 64;
static const float PI           = 3.14159265;

// Radii in pixels of the half image between which the sharp image turns into the blurred one.
static const float SHARP_RADIUS   = 0.25;
static const float BLURRED_RADIUS = 1.0;

// Blur in pixels of the half image. Negative in front of the focus.
float get_radius(float2 uv) {
    uint2 size;
    depth.GetDimensions(size.x, size.y);
    const int2  pixel  = int2((uv + get_view().jitter) * float2(size));
    const float value  = depth[clamp(pixel, 0, int2(size) - 1)];
    const float radius = get_blur_radius(value, constants.strength, constants.focus_depth);
    return clamp(radius, -constants.max_radius, constants.max_radius) * constants.half_height;
}

float get_blurred_part(float radius) {
    return smoothstep(SHARP_RADIUS, BLURRED_RADIUS, radius);
}

// Half image with the radius as alpha. Pixels with a very different blur do not mix.
[numthreads(8, 8, 1)]
void prepare_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    float3 colors[4];
    float  radii[4];
    float  nearest = constants.half_height;
    for (uint i = 0; i < 4; ++i) {
        const uint2 place = min(pixel * 2 + uint2(i & 1, i >> 1), constants.image_size - 1);
        colors[i]         = source[place].rgb;
        radii[i]          = get_radius((float2(place) + 0.5) / float2(constants.image_size));
        nearest           = min(nearest, radii[i]);
    }

    float4 sum = 0.0;
    for (uint j = 0; j < 4; ++j) {
        sum += float4(colors[j], 1.0) * saturate(1.0 - abs(radii[j] - nearest));
    }

    output[pixel] = float4(sum.rgb / sum.a, nearest);
}

// Each thread finds the largest near blur of a tile.
[numthreads(8, 8, 1)]
void measure_cs(uint2 tile : SV_DispatchThreadID) {
    if (any(tile >= constants.size)) {
        return;
    }

    uint2 size;
    source.GetDimensions(size.x, size.y);
    const uint2 first  = tile * constants.tile_size;
    const uint2 end    = min(first + constants.tile_size, size);
    float       radius = 0.0;
    for (uint y = first.y; y < end.y; ++y) {
        for (uint x = first.x; x < end.x; ++x) {
            radius = max(radius, -source[uint2(x, y)].a);
        }
    }

    output[tile] = radius;
}

// Blurred objects reach into the tiles around them.
[numthreads(8, 8, 1)]
void spread_cs(uint2 tile : SV_DispatchThreadID) {
    if (any(tile >= constants.size)) {
        return;
    }

    float radius = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            radius = max(radius, source[clamp(int2(tile) + int2(x, y), 0, int2(constants.size) - 1)].r);
        }
    }

    output[tile] = radius;
}

// Point in the opening of the lens. Returns its offset and the distance from the center before the blades cut it.
float3 get_lens_point(uint index) {
    const float distance = sqrt((float(index) + 0.5) / SAMPLE_COUNT);
    const float angle    = float(index) * 2.39996323;
    float       part     = 1.0;
    if (constants.blade_count >= 3) {
        const float side = 2.0 * PI / float(constants.blade_count);
        part             = cos(side * 0.5) / cos(fmod(angle, side) - side * 0.5);
    }

    return float3(cos(angle), sin(angle), 1.0) * distance * float3(part, part, 1.0);
}

// Without a filter, which would mix sharp and blurred pixels at borders.
float4 load_source(float2 uv) {
    return source[clamp(int2(uv * float2(constants.size)), 0, int2(constants.size) - 1)];
}

// Blur of everything behind the focus. In front of it, this is the background that appears at blurred borders.
// The color is multiplied with the alpha, which is zero for sharp pixels, so that these do not spread.
float4 blur_far(float2 uv, float2 pixel_size) {
    const float4 center = load_source(uv);
    const float  radius = abs(center.a);
    const bool   is_far = center.a > 0.0;
    const float  part   = get_blurred_part(radius);
    if (part <= 0.0) {
        return 0.0;
    }

    // Without any background in reach, the own color remains.
    float4 sum = float4(center.rgb, 1.0) * (is_far ? 1.0 : 0.01);
    for (uint i = 0; i < SAMPLE_COUNT; ++i) {
        const float3 place  = get_lens_point(i) * radius;
        const float4 color  = load_source(uv + place.xy * pixel_size);
        const float  weight = is_far ? saturate(color.a - place.z + 1.0) * get_blurred_part(color.a)
                                     : 1.0 - get_blurred_part(-color.a);
        sum += float4(color.rgb, 1.0) * weight;
    }

    return float4(sum.rgb / sum.a, 1.0) * part;
}

// Near objects cover more than their own pixels, so the result has an opacity. The color is multiplied with it.
float4 blur_near(float2 uv, float2 pixel_size) {
    uint2 tile_count;
    tiles.GetDimensions(tile_count.x, tile_count.y);
    const float2 place_in_tiles = uv / (pixel_size * float(constants.tile_size) * float2(tile_count));
    const float  radius         = tiles.SampleLevel(linear_clamp, place_in_tiles, 0).r;
    if (radius <= SHARP_RADIUS) {
        return 0.0;
    }

    float4 sum = 0.0;
    for (uint i = 0; i < SAMPLE_COUNT; ++i) {
        const float3 place = get_lens_point(i) * radius;
        const float4 color = load_source(uv + place.xy * pixel_size);
        const float  own   = -color.a;

        // A point with a small blur is found by few samples, but each of them receives more of its light.
        const float area = radius / max(own, BLURRED_RADIUS);
        sum += float4(color.rgb, 1.0) * (saturate(own - place.z + 1.0) * get_blurred_part(own) * max(area * area, 1.0));
    }

    const float opacity = saturate(sum.a / SAMPLE_COUNT);
    return float4(sum.rgb / max(sum.a, 1e-5) * opacity, opacity);
}

[numthreads(8, 8, 1)]
void blur_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    const float2 pixel_size = 1.0 / float2(constants.size);
    const float2 uv         = (float2(pixel) + 0.5) * pixel_size;
    output[pixel]           = constants.is_near != 0 ? blur_near(uv, pixel_size) : blur_far(uv, pixel_size);
}

// Closes the gaps between the samples.
[numthreads(8, 8, 1)]
void fill_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    const float2 pixel_size = 1.0 / float2(constants.size);
    const float2 uv         = (float2(pixel) + 0.5) * pixel_size;
    float4       sum        = 0.0;
    for (uint i = 0; i < 4; ++i) {
        const float2 corner = float2(i & 1, i >> 1) - 0.5;
        sum += source.SampleLevel(linear_clamp, uv + corner * pixel_size, 0);
    }

    output[pixel] = sum * 0.25;
}

[numthreads(8, 8, 1)]
void combine_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    const float2 uv    = (float2(pixel) + 0.5) / float2(constants.size);
    const float4 image = source[pixel];
    const float4 far   = far_part.SampleLevel(linear_clamp, uv, 0);
    const float4 near  = near_part.SampleLevel(linear_clamp, uv, 0);
    const float  part  = far.a > 1e-3 ? get_blurred_part(abs(get_radius(uv))) : 0.0;
    const float3 color = lerp(image.rgb, far.rgb / max(far.a, 1e-3), part);
    output[pixel]      = float4(color * (1.0 - near.a) + near.rgb, image.a);
}
