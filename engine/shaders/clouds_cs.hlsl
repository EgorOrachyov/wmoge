#include "clouds_cs.generated.hlsl"

#include "cloud_light.hlsl"
#include "noise.hlsl"
#include "scene.hlsl"
#include "sky_tiles.hlsl"

static const float MAX_LIGHT = 16000.0;
static const float NEW_PART  = 0.35;    // Of a calculated pixel. The rest hides noise.

// Whether the image shows sky within a distance around a position, in pixels at full resolution.
bool has_sky(float2 position, float border) {
    const float2 last = get_view().resolution - 1.0;
    const uint2  low  = uint2(clamp(position - border, 0.0, last)) / SKY_TILE_SIZE;
    const uint2  high = uint2(clamp(position + border, 0.0, last)) / SKY_TILE_SIZE;
    return mask[low] + mask[high] + mask[uint2(low.x, high.y)] + mask[uint2(high.x, low.y)] > 0.0;
}

[numthreads(8, 8, 1)]
void march_cs(uint2 id : SV_DispatchThreadID) {
    const View   view  = get_view();
    const uint2  pixel = id * 2 + constants.offset;
    const float2 uv    = (float2(pixel) + 0.5) / constants.size;
    if (any(pixel >= uint2(constants.size)) || !has_sky(uv * view.resolution, 12.0)) {
        output_light[id]    = float4(0.0, 0.0, 0.0, 1.0);
        output_distance[id] = 0.0;
        return;
    }

    const CloudInfo info      = cloud_info[0];
    const float3    ray       = get_view_ray(uv + view.jitter);
    const float     stretch   = length(ray);
    const float3    direction = ray / stretch;
    Clouds          result    = march_clouds(
        info, view.camera_position, direction, view.sun_direction, info.step_count, get_gradient_noise(id, info.frame));
    if (result.passed < 1.0 && info.haze_distance > 0.0) {
        uint3 size;
        haze.GetDimensions(size.x, size.y, size.z);
        const float  slice = sqrt(min(result.distance / stretch / info.haze_distance, 1.0)) - 0.5 / float(size.z);
        const float4 air   = haze.SampleLevel(linear_clamp, float3(uv + view.jitter, slice), 0);
        result.light       = result.light * air.a + air.rgb * info.haze_light * (1.0 - result.passed);
    }

    output_light[id]    = float4(min(result.light * view.exposure, MAX_LIGHT), result.passed);
    output_distance[id] = result.distance * 0.001;
}

// Result of the first pass at a pixel, from the closest calculated ones.
float4 get_new_light(float2 pixel, out float out_distance, out float4 out_low, out float4 out_high) {
    const float2 place    = (pixel - float2(constants.offset)) * 0.5;
    const int2   base     = int2(floor(place));
    const float2 fraction = place - float2(base);
    const int2   last     = int2((constants.size + 1.0) * 0.5) - 1;
    float4       sum      = 0.0;
    float        weights  = 0.0;
    out_distance          = 0.0;
    out_low               = 1e6;
    out_high              = 0.0;
    for (int y = -1; y <= 2; ++y) {
        for (int x = -1; x <= 2; ++x) {
            const int2  neighbor = clamp(base + int2(x, y), 0, last);
            const float distance = new_distance[neighbor];
            if (distance <= 0.0) {
                continue;
            }

            const float4 light   = new_light[neighbor];
            const float2 linear_parts = saturate(1.0 - abs(float2(x, y) - fraction));
            const float  weight  = linear_parts.x * linear_parts.y + 1e-4;
            out_low             = min(out_low, light);
            out_high            = max(out_high, light);
            sum += light * weight;
            out_distance += distance * weight;
            weights += weight;
        }
    }

    out_distance /= max(weights, 1e-6);
    return weights > 0.0 ? sum / weights : float4(0.0, 0.0, 0.0, 1.0);
}

[numthreads(8, 8, 1)]
void blend_cs(uint2 pixel : SV_DispatchThreadID) {
    const View   view = get_view();
    const float2 uv   = (float2(pixel) + 0.5) / constants.size;
    if (any(pixel >= uint2(constants.size)) || !has_sky(uv * view.resolution, 4.0)) {
        output_light[pixel]    = float4(0.0, 0.0, 0.0, 1.0);
        output_distance[pixel] = 0.0;
        return;
    }

    float  distance;
    float4 low, high;
    float4 result = get_new_light(float2(pixel), distance, low, high);
    if (constants.has_history != 0) {
        // Clouds are so far away that their own movement does not matter here.
        const float3 direction = normalize(get_view_ray(uv + view.jitter));
        const float3 position  = view.camera_position + direction * (distance * 1000.0);
        const float4 clip      = mul(view.previous_clip_from_world, float4(position, 1.0));
        const float2 old_uv    = get_uv(clip);
        const bool   is_inside = clip.w > 0.0 && all(old_uv >= 0.0) && all(old_uv <= 1.0);
        if (is_inside && all(old_distance.GatherRed(linear_clamp, old_uv) > 0.0)) {
            float4 old = old_light.SampleLevel(linear_clamp, old_uv, 0);
            old.rgb *= view.exposure / view.previous_exposure;
            const float4 border = (high - low) * 0.25;
            const bool   is_new = all(pixel % 2 == constants.offset);
            old                 = clamp(old, low - border, high + border);
            result              = lerp(old, result, is_new ? NEW_PART : 0.0);
        }
    }

    output_light[pixel]    = result;
    output_distance[pixel] = distance;
}
