#include "reflections_cs.generated.hlsl"

#include "gbuffer.hlsl"
#include "motion.hlsl"
#include "noise.hlsl"

static const float PI             = 3.14159265;
static const uint  LAST_MIP       = 7;
static const float FADE_BORDER    = 0.08; // Part of the image in which reflections end softly.
static const float EDGE_DISTANCE  = 0.03; // Part of the distance that separates two surfaces.

// Each pixel of the small image stands for the upper left one of four.
uint2 get_full_pixel(uint2 pixel) {
    return min(pixel * 2, uint2(get_view().resolution) - 1);
}

float get_distance(float pixel_depth) {
    return get_view().near_distance / max(pixel_depth, 1e-9);
}

float3 get_normal(uint2 pixel) {
    return normalize(gbuffer_normal[pixel].xyz * 2.0 - 1.0);
}

// One for smooth surfaces, falling to zero at the limit.
float get_roughness_weight(float roughness) {
    return saturate((constants.max_roughness - roughness) / max(constants.max_roughness * 0.3, 1e-3));
}

// Random direction of a tiny mirror on a rough surface that is visible from `view`, by Eric Heitz.
float3 sample_visible_normal(float3 view, float alpha, float2 random) {
    const float3 stretched = normalize(float3(alpha * view.xy, view.z));
    const float  size      = dot(stretched.xy, stretched.xy);
    const float3 right     = size > 1e-8 ? float3(-stretched.y, stretched.x, 0.0) / sqrt(size) : float3(1.0, 0.0, 0.0);
    const float3 up        = cross(stretched, right);
    const float  radius    = sqrt(random.x);
    const float  angle     = 2.0 * PI * random.y;
    const float  x         = radius * cos(angle);
    const float  part      = 0.5 * (1.0 + stretched.z);
    const float  y         = lerp(sqrt(1.0 - x * x), radius * sin(angle), part);
    const float3 normal    = x * right + y * up + sqrt(max(1.0 - x * x - y * y, 0.0)) * stretched;
    return normalize(float3(alpha * normal.xy, max(normal.z, 1e-6)));
}

float3 get_ray_direction(uint2 id, float3 normal, float3 to_viewer, float roughness) {
    const float alpha = roughness * roughness;
    if (alpha < 0.002) {
        return reflect(-to_viewer, normal);
    }

    // Rare directions would only add noise.
    const float2 random = float2(
        get_gradient_noise(id, constants.noise_frame) * 0.8,
        get_gradient_noise(id.yx + 31, constants.noise_frame));
    const float3 right  = normalize(abs(normal.y) < 0.9 ? cross(float3(0.0, 1.0, 0.0), normal) : cross(float3(1.0, 0.0, 0.0), normal));
    const float3 up     = cross(normal, right);
    const float3 view   = float3(dot(to_viewer, right), dot(to_viewer, up), max(dot(to_viewer, normal), 1e-3));
    const float3 tilted = sample_visible_normal(view, alpha, random);
    return reflect(-to_viewer, normalize(right * tilted.x + up * tilted.y + normal * tilted.z));
}

// Follow a ray through the image. Empty areas are crossed in large steps with the help of the depth pyramid.
bool find_hit(float3 origin, float3 direction, out float2 out_uv) {
    out_uv = 0.0;

    // Depth changes evenly along the ray in the image. Rays toward the viewer end in front of the camera.
    const View   view  = get_view();
    const float4 begin = mul(view.clip_from_world, float4(origin, 1.0));
    const float4 along = mul(view.clip_from_world, float4(direction, 0.0));
    const float  reach = along.w < 0.0 ? (begin.w - view.near_distance * 1.01) / -along.w : 1e4;
    if (reach <= 0.0) {
        return false;
    }

    const float4 end      = begin + along * reach;
    const float2 image    = view.resolution;
    const float3 start    = float3(get_uv(begin) * image, begin.z / begin.w);
    const float3 way      = float3(get_uv(end) * image, end.z / end.w) - start;
    const float2 safe_way = float2(abs(way.x) > 1e-4 ? way.x : 1e-4, abs(way.y) > 1e-4 ? way.y : 1e-4);
    const float2 forward  = step(0.0, safe_way);
    const float2 border   = (forward * image - start.xy) / safe_way;
    const float  limit    = min(1.0, min(border.x, border.y));

    // Leave the area of the pixel itself.
    const float2 leaving = ((floor(start.xy / 2.0) + forward) * 2.0 + (forward * 2.0 - 1.0) * 0.02 - start.xy) / safe_way;
    float        part    = max(min(leaving.x, leaving.y), 0.0);
    uint         mip     = 0;
    for (uint i = 0; i < constants.step_count && part < limit; ++i) {
        const float3 position = start + way * part;
        const float  size     = float(2u << mip);
        const float2 cell     = floor(position.xy / size);
        const float2 corner   = (cell + forward) * size + (forward * 2.0 - 1.0) * 0.02;
        const float2 parts    = (corner - start.xy) / safe_way;
        const float  next     = max(min(min(parts.x, parts.y), limit + 1e-4), part + 1e-6);
        const float  exit     = start.z + way.z * next;
        const float2 depths   = depth_pyramid.Load(int3(cell, mip)); // Farthest, then nearest.
        if (min(position.z, exit) > depths.y) {
            part = next;
            mip  = min(mip + 1, LAST_MIP);
        } else if (mip > 0) {
            --mip;
        } else {
            // The surface that the ray leaves is in front of it only at the edges of an area, not in its middle.
            const float3 middle  = start + way * ((part + next) * 0.5);
            const float  surface = depth[uint2(clamp(middle.xy, 0.0, image - 1.0))];
            if (middle.z <= surface && get_distance(middle.z) < get_distance(surface) + constants.thickness) {
                out_uv = middle.xy / image;
                return true;
            }

            part = next;
        }
    }

    return false;
}

[numthreads(8, 8, 1)]
void trace_cs(uint2 id : SV_DispatchThreadID) {
    if (any(id >= constants.size)) {
        return;
    }

    output[id] = 0.0;
    const View  view        = get_view();
    const uint2 pixel       = get_full_pixel(id);
    const float pixel_depth = depth[pixel];
    const float roughness   = gbuffer_surface[pixel].x;
    const float strength    = get_roughness_weight(roughness);
    if (pixel_depth == 0.0 || strength <= 0.0 || get_object_shading(gbuffer_object[pixel]) == SHADING_MODEL_UNLIT) {
        return;
    }

    const float3 position  = get_world_position((float2(pixel) + 0.5) * view.pixel_size, pixel_depth);
    const float3 normal    = get_normal(pixel);
    const float3 to_viewer = normalize(view.camera_position - position);
    const float3 direction = get_ray_direction(id, normal, to_viewer, roughness);
    if (dot(direction, normal) <= 0.0) {
        return;
    }

    float2       uv;
    const float3 origin = position + normal * (0.002 * get_distance(pixel_depth));
    if (!find_hit(origin, direction, uv)) {
        return;
    }

    // The sky has no surface, and the back of an object is not in the image.
    const uint2 hit = min(uint2(uv * view.resolution), uint2(view.resolution) - 1);
    if (depth[hit] == 0.0 || dot(get_normal(hit), direction) > 0.05) {
        return;
    }

    const float2 inside     = min(uv, 1.0 - uv) / FADE_BORDER;
    const float  confidence = saturate(inside.x) * saturate(inside.y) * strength;
    output[id]              = float4(max(source.SampleLevel(linear_clamp, uv, 0).rgb, 0.0), 1.0) * confidence;
}

// Limits the weight of very bright pixels, which would flicker otherwise.
float get_dark_weight(float3 color) {
    return 1.0 / (1.0 + max(color.r, max(color.g, color.b)));
}

[numthreads(8, 8, 1)]
void smooth_cs(uint2 id : SV_DispatchThreadID) {
    if (any(id >= constants.size)) {
        return;
    }

    const uint2 pixel       = get_full_pixel(id);
    const float pixel_depth = depth[pixel];
    const float roughness   = gbuffer_surface[pixel].x;
    if (pixel_depth == 0.0 || get_roughness_weight(roughness) <= 0.0) {
        output[id] = 0.0;
        return;
    }

    // Smooth surfaces keep their sharp reflections.
    const float  distance   = get_distance(pixel_depth);
    const float3 normal     = get_normal(pixel);
    const float  spread     = lerp(0.25, 2.0, saturate(roughness * 4.0));
    const int2   last       = int2(constants.size) - 1;
    float4       sum        = 0.0;
    float        weight_sum = 0.0;
    float4       average    = 0.0;
    float4       square     = 0.0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            const int2   neighbor = clamp(int2(id) + int2(x, y), 0, last);
            const uint2  place    = get_full_pixel(neighbor);
            const float4 value    = source[neighbor];
            const float  edge     = saturate(1.0 - abs(get_distance(depth[place]) - distance) / (distance * EDGE_DISTANCE));
            const float  facing   = pow(saturate(dot(get_normal(place), normal)), 32.0);
            const float  weight   = exp(-0.5 * float(x * x + y * y) / (spread * spread)) * edge * facing
                * get_dark_weight(value.rgb);
            sum += value * weight;
            weight_sum += weight;
            average += value / 25.0;
            square += value * value / 25.0;
        }
    }

    float4 result = sum / max(weight_sum, 1e-6);
    if (constants.has_history != 0) {
        const View   view = get_view();
        const float2 uv =
            (float2(pixel) + 0.5) * view.pixel_size - get_pixel_motion(pixel, pixel_depth, gbuffer_motion[pixel].xy);
        if (all(uv >= 0.0) && all(uv <= 1.0)) {
            float4 old = history.SampleLevel(linear_clamp, uv, 0);
            old.rgb *= view.exposure / view.previous_exposure;
            const float4 deviation = sqrt(max(square - average * average, 0.0)) * 1.5;
            const float4 limited   = clamp(old, average - deviation, average + deviation);

            // Few rays of a rough surface may hit by chance, so its history gives in only slowly.
            old = lerp(limited, old, 0.75 * saturate(roughness * 4.0));
            result                 = lerp(old, result, lerp(0.5, constants.blend, saturate(roughness * 4.0)));
        }
    }

    output[id] = max(result, 0.0);
}
