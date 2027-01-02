#include "sky_cubemap_cs.generated.hlsl"

#include "cloud_light.hlsl"
#include "panorama.hlsl"
#include "scene.hlsl"
#include "sky_view.hlsl"

static const uint  SKY_TEXTURE    = 2; // Same values as SkyMode.
static const uint  SKY_ATMOSPHERE = 3;
static const uint  CLOUD_STEPS    = 24;
static const uint  SAMPLES        = 128;
static const float MAX_LIGHT      = 60000.0; // Nits that the format can store.

// Direction to a pixel of a cube, whose faces look along +X, -X, +Y, -Y, +Z and -Z.
float3 get_cube_direction(uint3 id, float size) {
    const float2 place = (float2(id.xy) + 0.5) / size * 2.0 - 1.0;
    float3       direction;
    switch (id.z) {
        case 0: direction = float3(1.0, -place.y, -place.x); break;
        case 1: direction = float3(-1.0, -place.y, place.x); break;
        case 2: direction = float3(place.x, 1.0, place.y); break;
        case 3: direction = float3(place.x, -1.0, -place.y); break;
        case 4: direction = float3(place.x, -place.y, 1.0); break;
        default: direction = float3(-place.x, -place.y, -1.0); break;
    }

    return normalize(direction);
}

[numthreads(8, 8, 1)]
void draw_cs(uint3 id : SV_DispatchThreadID) {
    const View   view        = get_view();
    const float3 direction   = get_cube_direction(id, float(constants.size));
    const float  pixel_angle = PI * 0.5 / float(constants.size);
    float3       light       = constants.color;
    if (constants.mode == SKY_TEXTURE) {
        light *= sample_panorama(constants.texture, direction, pixel_angle);
    } else if (constants.mode == SKY_ATMOSPHERE) {
        light *= get_sky_light(get_altitude(view.camera_position), direction, view.sun_direction);
    }

    if (constants.has_clouds != 0) {
        const Clouds clouds =
            march_clouds(cloud_info[0], view.camera_position, direction, view.sun_direction, CLOUD_STEPS, 0.5);
        light = light * clouds.passed + clouds.light;
    }

    light      = lerp(constants.ground, light, smoothstep(-pixel_angle, pixel_angle, direction.y));
    output[id] = float4(min(light, MAX_LIGHT), 1.0);
}

// Average of the light that a surface of this roughness mirrors toward its normal.
[numthreads(8, 8, 1)]
void blur_cs(uint3 id : SV_DispatchThreadID) {
    const float3 normal = get_cube_direction(id, float(constants.size));
    if (constants.roughness <= 0.0) {
        output[id] = sharp.SampleLevel(linear_clamp, normal, 0);
        return;
    }

    const float3 helper  = abs(normal.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 right   = normalize(cross(helper, normal));
    const float3 up      = cross(normal, right);
    const float  alpha   = constants.roughness * constants.roughness;
    float3       sum     = 0.0;
    float        weights = 0.0;
    for (uint i = 0; i < SAMPLES; ++i) {
        // Directions of tiny mirrors on the surface, as often as they occur.
        const float  part   = (float(i) + 0.5) / float(SAMPLES);
        const float  angle  = 2.0 * PI * float(reversebits(i)) / 4294967296.0;
        const float  cosine = sqrt((1.0 - part) / (1.0 + (alpha * alpha - 1.0) * part));
        const float  sine   = sqrt(1.0 - cosine * cosine);
        const float3 facet  = right * (sine * cos(angle)) + up * (sine * sin(angle)) + normal * cosine;
        const float  weight = 2.0 * cosine * cosine - 1.0; // Cosine between the normal and the mirrored direction.
        if (weight > 0.0) {
            sum += sharp.SampleLevel(linear_clamp, 2.0 * cosine * facet - normal, 0).rgb * weight;
            weights += weight;
        }
    }

    output[id] = float4(sum / weights, 1.0);
}
