#include "sky_cs.generated.hlsl"

#include "panorama.hlsl"
#include "scene.hlsl"
#include "sky_tiles.hlsl"
#include "sky_view.hlsl"

static const uint  SKY_TEXTURE    = 2; // Same values as SkyMode.
static const uint  SKY_ATMOSPHERE = 3;
static const float MAX_LIGHT      = 16000.0; // The sun must not become infinite in the image.

float3 rotate(float4 rotation, float3 value) {
    return value + 2.0 * cross(rotation.xyz, cross(rotation.xyz, value) + rotation.w * value);
}

// Disk of the sun or moon.
float3 get_sun(SkyInfo info, float3 direction, float pixel_angle) {
    const float3 to_sun = get_view().sun_direction;
    const float  cosine = dot(direction, to_sun);
    const float3 side   = direction - to_sun * cosine;
    const float  size   = sin(info.sun_radius);
    const float  place  = length(side) / size; // One at the border.
    const float  inside = saturate((1.0 - place) * info.sun_radius / pixel_angle + 0.5);
    if (cosine <= 0.0 || inside <= 0.0) {
        return 0.0;
    }

    float3 light = info.sun_illuminance * inside / (PI * size * size);
    if (info.has_sun_texture != 0) {
        const float3 right = normalize(cross(to_sun, abs(to_sun.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0)));
        const float2 uv    = 0.5 + 0.5 * float2(dot(side, right), -dot(side, cross(right, to_sun))) / size;
        light *= sample_texture_level(info.sun_texture & 0xFFFF, info.sun_texture >> 16, uv, 0.0).rgb;
    } else {
        light *= 0.4 + 0.6 * sqrt(saturate(1.0 - place * place)); // The border is darker.
    }

    return light;
}

float3 get_atmosphere(SkyInfo info, float3 direction, float pixel_angle) {
    const View  view     = get_view();
    const float altitude = get_altitude(view.camera_position);
    float3      light    = get_sky_light(altitude, direction, view.sun_direction) * info.sun_illuminance;
    const float above    = smoothstep(-pixel_angle, pixel_angle, direction.y - get_horizon(altitude));
    if (above > 0.0) {
        float3 distant = get_sun(info, direction, pixel_angle);
        if (info.has_stars != 0) {
            distant += sample_panorama(info.stars, rotate(info.star_rotation, direction), pixel_angle) * info.star_intensity;
        }

        light += distant * get_transmittance(altitude, direction.y) * above;
    }

    return light;
}

[numthreads(16, 16, 1)]
void sky_cs(uint3 group : SV_GroupID, uint3 offset : SV_GroupThreadID) {
    const View  view  = get_view();
    const uint  tile  = tiles[group.x];
    const uint2 pixel = uint2(tile & 0xFFFF, tile >> 16) * SKY_TILE_SIZE + offset.xy;
    if (any(float2(pixel) >= view.resolution) || depth[pixel] > 0.0) {
        return;
    }

    const SkyInfo info        = sky[0];
    const float2  uv          = (float2(pixel) + 0.5) * view.pixel_size;
    const float3  ray         = get_view_ray(uv);
    const float3  direction   = normalize(ray);
    const float   pixel_angle = length(get_view_ray(uv + float2(0.0, view.pixel_size.y)) - ray) / length(ray);
    float3        light       = info.color;
    if (info.mode == SKY_TEXTURE) {
        light *= sample_panorama(info.texture, direction, pixel_angle);
    } else if (info.mode == SKY_ATMOSPHERE) {
        light = get_atmosphere(info, direction, pixel_angle);
    }

    light = min(light * view.exposure, MAX_LIGHT);
    if (info.has_clouds != 0) {
        const float4 cloud = clouds.SampleLevel(linear_clamp, uv - view.jitter, 0);
        light              = light * cloud.a + cloud.rgb;
    }

    output[pixel] = float4(light, 1.0);
}
