#include "fog_light_cs.generated.hlsl"

#include "fog_light.hlsl"
#include "indirect.hlsl"

// Light and density of the previous frame around the center of a cell. The weight of the new ones is one without them.
float4 blend_history(FogInfo info, uint3 cell, float4 current) {
    if (constants.has_history == 0) {
        return current;
    }

    const View   view     = get_view();
    const float3 center   = (float3(cell) + 0.5) / info.grid_size;
    const float3 position = view.camera_position + get_view_ray(center.xy) * get_fog_distance(info, center.z);
    const float4 clip     = mul(view.previous_clip_from_world, float4(position, 1.0));
    const float3 place    = float3(get_uv(clip), get_fog_slice(info, clip.w));
    if (clip.w <= 0.0 || any(place < 0.0) || any(place > 1.0)) {
        return current;
    }

    float4 old = history.SampleLevel(linear_clamp, place, 0);
    old.rgb *= view.exposure / view.previous_exposure;
    return lerp(old, current, constants.blend);
}

[numthreads(4, 4, 4)]
void fog_light_cs(uint3 cell : SV_DispatchThreadID) {
    const FogInfo info = fog_info[0];
    if (any(cell >= uint3(info.grid_size))) {
        return;
    }

    const View   view  = get_view();
    const float4 air   = media[cell];
    const float4 glow  = emission[cell];
    float3       light = 0.0;
    if (any(air.rgb > 0.0)) {
        const float3 place = (float3(cell) + get_fog_cell_offset(cell, constants.frame)) / info.grid_size;
        const float3 ray   = get_view_ray(place.xy);
        AirPoint     air_point;
        air_point.distance   = get_fog_distance(info, place.z);
        air_point.position   = view.camera_position + ray * air_point.distance;
        air_point.direction  = normalize(ray);
        air_point.size       = air_point.distance * length(ray) / info.grid_size.y * 0.5;
        air_point.anisotropy = glow.a;

        // Light from everywhere is the same in all directions, so it needs no angle.
        const uint3 view_cell = get_cell(place.xy * view.resolution, air_point.position);
        light                 = get_average_light(get_probe_light(air_point.position, 0.0, view_cell));
        light += scatter_lights(info, air_point, place.xy, false);
        if (any(view.sun_illuminance > 0.0)) {
            light += view.sun_illuminance
                * (get_phase(air_point.anisotropy, dot(air_point.direction, view.sun_direction))
                   * get_sun_shadow_in_air(air_point.position) * get_cloud_shadow(air_point.position));
        }
    }

    output[cell] = blend_history(info, cell, float4((light * air.rgb + glow.rgb) * view.exposure, air.a));
}
