#include "fake_lights_vs_ps.generated.hlsl"

#include "gbuffer.hlsl"
#include "lights.hlsl"

struct FakeLightVaryings {
    float4               position : SV_Position;
    nointerpolation uint light : LIGHT;
};

// Borders of a sphere in clip space as left, bottom, right, top. Too large rather than too small.
float4 get_screen_bounds(float4 sphere) {
    const View view   = get_view();
    float4     result = float4(1.0, 1.0, -1.0, -1.0);
    for (uint corner = 0; corner < 8; ++corner) {
        const float3 side = float3(corner & 1, (corner >> 1) & 1, corner >> 2) * 2.0 - 1.0;
        const float4 clip = mul(view.clip_from_world, float4(sphere.xyz + side * sphere.w, 1.0));
        if (clip.w < view.near_distance) {
            return float4(-1.0, -1.0, 1.0, 1.0);
        }

        const float2 place = clip.xy / clip.w;
        result             = float4(min(result.xy, place), max(result.zw, place));
    }

    return clamp(result, -1.0, 1.0);
}

FakeLightVaryings fake_light_vs(uint vertex : SV_VertexID, uint light : SV_InstanceID) {
    static const uint CORNERS[6] = {0, 1, 2, 2, 1, 3};

    const float4 borders = get_screen_bounds(bounds[light]);
    const uint   corner  = CORNERS[vertex];

    FakeLightVaryings output;
    output.position = float4(
        (corner & 1) != 0 ? borders.z : borders.x,
        (corner >> 1) != 0 ? borders.w : borders.y,
        0.0,
        1.0);
    output.light = light;
    return output;
}

float4 fake_light_ps(FakeLightVaryings varyings) : SV_Target {
    const View  view        = get_view();
    const int2  pixel       = int2(varyings.position.xy);
    const float pixel_depth = depth[pixel];
    const uint  object      = gbuffer_object[pixel];
    if (pixel_depth == 0.0 || get_object_shading(object) == SHADING_MODEL_UNLIT) {
        discard;
    }

    const Light  light            = fake_lights[varyings.light];
    const float3 position         = get_world_position(varyings.position.xy * view.pixel_size, pixel_depth);
    const float3 offset           = light.position - position;
    const float  distance_squared = dot(offset, offset);
    if (distance_squared >= light.range * light.range) {
        discard;
    }

    const Surface surface =
        unpack_surface(gbuffer_color[pixel], gbuffer_normal[pixel], gbuffer_surface[pixel], object);
    const float  distance = sqrt(max(distance_squared, 1e-8));
    const float3 to_light = offset / distance;
    float3       result   = light.intensity * get_distance_falloff(light, distance_squared)
                    * saturate(dot(surface.normal, to_light)) * make_surface_brdf(surface).diffuse / PI;
    if ((light.flags & LIGHT_SPOT) != 0) {
        result *= get_cone_falloff(light, to_light);
    }

    if ((light.flags & LIGHT_HAS_PATTERN) != 0) {
        result *= get_light_pattern(light, to_light, distance, get_view_distance(position));
    }

    return float4(result * view.exposure, 0.0);
}
