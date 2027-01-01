#include "ambient_occlusion_cs.generated.hlsl"

#include "noise.hlsl"
#include "scene.hlsl"

static const float PI           = 3.14159265;
static const float HALF_PI      = 1.57079633;
static const float MAX_RADIUS   = 160.0; // Pixels. Close surfaces would read all over the image.
static const float EDGE_DISTANCE = 0.03; // Part of the distance that separates two surfaces.

// Each pixel of the small image stands for the upper left one of four.
uint2 get_full_pixel(uint2 pixel) {
    return min(pixel * 2, uint2(get_view().resolution) - 1);
}

float get_distance(uint2 pixel) {
    return get_view().near_distance / max(depth[pixel], 1e-9);
}

float3 get_position(uint2 pixel) {
    return get_world_position((float2(pixel) + 0.5) * get_view().pixel_size, max(depth[pixel], 1e-9));
}

// Highest direction in which a surface blocks light, as the cosine of its angle to the viewer.
float find_horizon(uint2 pixel, float3 position, float3 to_viewer, float2 direction, float start, float lowest) {
    const int2 last    = int2(get_view().resolution) - 1;
    float      horizon = lowest;
    for (uint i = 0; i < constants.step_count; ++i) {
        const float part     = (i + start) / constants.step_count;
        const int2  offset   = int2(round(direction * (part * part) + sign(direction) * 0.5));
        const int2  neighbor = clamp(int2(pixel) + offset, 0, last);
        if (all(neighbor == int2(pixel))) {
            continue;
        }

        const float3 delta  = get_position(neighbor) - position;
        const float  length = sqrt(dot(delta, delta));
        const float  cosine = dot(delta, to_viewer) / max(length, 1e-5);
        const float  weight = saturate(2.0 - 2.0 * length / constants.radius);
        horizon             = max(horizon, lerp(lowest, cosine, weight));
    }

    return horizon;
}

// Light that arrives between the normal and a horizon, weighted by its angle to the normal.
float integrate_arc(float horizon, float normal_angle, float normal_cosine) {
    return (normal_cosine + 2.0 * horizon * sin(normal_angle) - cos(2.0 * horizon - normal_angle)) * 0.25;
}

// GTAO by Jorge Jimenez and others: exact light inside each slice through the viewer.
[numthreads(8, 8, 1)]
void trace_cs(uint2 id : SV_DispatchThreadID) {
    if (any(id >= constants.size)) {
        return;
    }

    const View  view   = get_view();
    const uint2 pixel  = get_full_pixel(id);
    const float radius = min(constants.radius * constants.pixels_per_meter / get_distance(pixel), MAX_RADIUS);
    if (depth[pixel] == 0.0 || radius < 1.5) {
        output[id] = 1.0;
        return;
    }

    const float3 position  = get_position(pixel);
    const float3 to_viewer = normalize(view.camera_position - position);
    const float3 normal    = normalize(gbuffer_normal[pixel].xyz * 2.0 - 1.0);
    const float3 right     = view.view_from_world[0].xyz;
    const float3 up        = view.view_from_world[1].xyz;
    const float  turn      = get_gradient_noise(id, constants.noise_frame);
    const float  start     = frac(turn * 7.3 + get_gradient_noise(id.yx + 17, constants.noise_frame));

    float sum = 0.0;
    for (uint slice = 0; slice < constants.slice_count; ++slice) {
        const float  angle      = (slice + turn) * PI / constants.slice_count;
        const float2 direction  = float2(cos(angle), sin(angle));
        const float3 along      = right * direction.x + up * direction.y;
        const float3 tangent    = along - dot(along, to_viewer) * to_viewer;
        const float3 axis       = normalize(cross(tangent, to_viewer));
        const float3 projected  = normal - axis * dot(normal, axis);
        const float  size       = max(length(projected), 1e-4);
        const float  cosine     = saturate(dot(projected, to_viewer) / size);
        const float  side       = dot(tangent, projected) < 0.0 ? -1.0 : 1.0;
        const float  tilt       = side * acos(cosine);
        const float2 step       = float2(direction.x, -direction.y) * radius;
        const float  horizon0   = find_horizon(pixel, position, to_viewer, step, start, cos(tilt + HALF_PI));
        const float  horizon1   = find_horizon(pixel, position, to_viewer, -step, start, cos(tilt - HALF_PI));
        const float  low        = -acos(clamp(horizon1, -1.0, 1.0));
        const float  high       = acos(clamp(horizon0, -1.0, 1.0));
        sum += size * (integrate_arc(low, tilt, cosine) + integrate_arc(high, tilt, cosine));
    }

    output[id] = pow(saturate(sum / constants.slice_count), constants.strength);
}

float get_edge_weight(float distance, float center) {
    return saturate(1.0 - abs(distance - center) / (center * EDGE_DISTANCE));
}

[numthreads(8, 8, 1)]
void smooth_cs(uint2 id : SV_DispatchThreadID) {
    if (any(id >= constants.size)) {
        return;
    }

    const float center     = get_distance(get_full_pixel(id));
    float       sum        = source[id];
    float       weight_sum = 1.0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            const uint2 neighbor = clamp(int2(id) + int2(x, y), 0, int2(constants.size) - 1);
            const float weight   = get_edge_weight(get_distance(get_full_pixel(neighbor)), center);
            sum += source[neighbor] * weight;
            weight_sum += weight;
        }
    }

    output[id] = sum / weight_sum;
}

[numthreads(8, 8, 1)]
void enlarge_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    const uint2  last     = (constants.size + 1) / 2 - 1;
    const uint2  base     = pixel / 2;
    const float2 fraction = float2(pixel % 2) * 0.5;
    const float  center   = get_distance(pixel);
    float        sum      = 0.0;
    float        weights  = 0.0;
    for (uint i = 0; i < 4; ++i) {
        const uint2  offset   = uint2(i & 1, i >> 1);
        const uint2  neighbor = min(base + offset, last);
        const float2 linears  = lerp(1.0 - fraction, fraction, float2(offset));
        const float  weight =
            linears.x * linears.y * (get_edge_weight(get_distance(get_full_pixel(neighbor)), center) + 1e-3);
        sum += source[neighbor] * weight;
        weights += weight;
    }

    output[pixel] = depth[pixel] > 0.0 ? sum / weights : 1.0;
}
