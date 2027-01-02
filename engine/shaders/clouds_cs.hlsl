#include "clouds_cs.generated.hlsl"

#include "clouds.hlsl"
#include "noise.hlsl"
#include "phase.hlsl"
#include "scene.hlsl"
#include "sky_tiles.hlsl"

static const float PLANET_RADIUS  = 6360000.0; // Meters.
static const float MAX_DISTANCE   = 60000.0;   // At which the clouds end.
static const float MAX_WAY        = 25000.0;   // Through the layer.
static const uint  SUN_STEPS      = 6;
static const float MAX_LIGHT      = 16000.0;
static const float NEW_PART       = 0.35;      // Of a calculated pixel. The rest hides noise.

// Whether the image shows sky within a distance around a position, in pixels at full resolution.
bool has_sky(float2 position, float border) {
    const float2 last = get_view().resolution - 1.0;
    const uint2  low  = uint2(clamp(position - border, 0.0, last)) / SKY_TILE_SIZE;
    const uint2  high = uint2(clamp(position + border, 0.0, last)) / SKY_TILE_SIZE;
    return mask[low] + mask[high] + mask[uint2(low.x, high.y)] + mask[uint2(high.x, low.y)] > 0.0;
}

// Distance to a height above the camera over the round planet.
float get_distance_to_height(float rise, float height) {
    const float curve = (1.0 - rise * rise) / (2.0 * PLANET_RADIUS);
    return 2.0 * height / (rise + sqrt(rise * rise + 4.0 * curve * height));
}

// Part of the sunlight that arrives through the clouds above, for several orders of scattering at once. Each order
// passes more easily and spreads more evenly than the one before, an approximation by Magnus Wrenninge.
float get_sunlight(CloudInfo info, float2 position, float height, float cosine, float noise) {
    const float3 to_sun = get_view().sun_direction;
    float        depth  = 0.0;
    float        begin  = 0.0;
    for (uint i = 0; i < SUN_STEPS; ++i) {
        const float part = float(i + 1) / float(SUN_STEPS);
        const float end  = info.thickness * part * part;
        const float way  = lerp(begin, end, noise);
        depth += get_cloud_density(
                     info, position + to_sun.xz * way, height + to_sun.y * way / info.thickness, i < 2)
            * (end - begin);
        begin = end;
    }

    float sum      = 0.0;
    float strength = 1.0;
    float shape    = 1.0;
    for (uint order = 0; order < 4; ++order) {
        const float phase = lerp(get_phase(0.8 * shape, cosine), get_phase(-0.3 * shape, cosine), 0.3);
        sum += strength * phase * exp(-depth * shape);
        strength *= 0.65;
        shape *= 0.4;
    }

    return sum;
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

    // The camera is always below the clouds.
    const CloudInfo info      = cloud_info[0];
    const float3    ray       = get_view_ray(uv + view.jitter);
    const float     stretch   = length(ray);
    const float3    direction = ray / stretch;
    const float     base      = max(info.base_height - view.camera_position.y, 1.0);
    const float     horizon   = -sqrt(2.0 * max(view.camera_position.y, 0.0) / PLANET_RADIUS);
    const float     begin     = get_distance_to_height(direction.y, base);
    float3          light     = 0.0;
    float           passed    = 1.0;
    float           mean      = min(begin, MAX_DISTANCE);
    if (direction.y > horizon && begin < MAX_DISTANCE) {
        const float end    = min(get_distance_to_height(direction.y, base + info.thickness), begin + MAX_WAY);
        const float step   = (end - begin) / float(info.step_count);
        const float cosine = dot(direction, view.sun_direction);
        const float noise  = get_gradient_noise(id, info.frame);
        const float curve  = (1.0 - direction.y * direction.y) / (2.0 * PLANET_RADIUS);
        float       sum    = 0.0;
        for (uint i = 0; i < info.step_count && passed > 0.01; ++i) {
            const float  way      = begin + (float(i) + noise) * step;
            const float2 position = view.camera_position.xz + direction.xz * way;
            const float  height   = (way * (direction.y + curve * way) - base) / info.thickness;
            const float  density  = get_cloud_density(info, position, height, true);
            if (density <= 0.0) {
                continue;
            }

            // Ambient light comes mostly from above.
            const float3 sun    = info.sun_light * get_sunlight(info, position, height, cosine, noise);
            const float3 source = sun + info.ambient * lerp(0.3, 1.0, saturate(height));
            const float  part   = passed * (1.0 - exp(-density * step));
            light += source * part;
            sum += way * part;
            passed -= part;
        }

        if (passed < 1.0) {
            mean = sum / (1.0 - passed);
        }

        // Distant clouds disappear in the haze.
        float visible = 1.0 - smoothstep(0.5, 1.0, begin / MAX_DISTANCE);
        light *= visible;
        passed = lerp(1.0, passed, visible);
        if (info.haze_distance > 0.0) {
            uint3 size;
            haze.GetDimensions(size.x, size.y, size.z);
            const float  slice = sqrt(min(mean / stretch / info.haze_distance, 1.0)) - 0.5 / float(size.z);
            const float4 air   = haze.SampleLevel(linear_clamp, float3(uv + view.jitter, slice), 0);
            light              = light * air.a + air.rgb * info.haze_light * (1.0 - passed);
        }
    }

    output_light[id]    = float4(min(light * view.exposure, MAX_LIGHT), passed);
    output_distance[id] = mean * 0.001;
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
