// Use of the finished fog. Shaders that include this file declare `fog_info`, `fog_grid` and `linear_clamp` in set 2.
#pragma once

#include "fog_common.hlsl"

// What happens to light on its way to the camera.
struct Fog {
    float3 light; // Added by the air, already exposed.
    float  transmittance;
};

// Integral of the height fog over the height, starting at the base.
float get_height_integral(FogInfo info, float height) {
    return height < 0.0 ? height : info.falloff * (1.0 - exp(-height / info.falloff));
}

// Part of the light that passes the height fog between two points. Density and light are simple enough for a formula.
float get_height_transmittance(FogInfo info, float3 begin, float3 end) {
    const float low  = begin.y - info.base_height;
    const float high = end.y - info.base_height;
    const float rise = high - low;
    const float mean = abs(rise) > 0.01 ? (get_height_integral(info, high) - get_height_integral(info, low)) / rise
                                        : get_height_density(info, begin.y) / max(info.density, 1e-9);
    return exp(-info.density * mean * length(end - begin));
}

// Fog between the camera and a point of the image, whose distance is measured along the view.
Fog get_fog(float2 uv, float distance) {
    const View    view = get_view();
    const FogInfo info = fog_info[0];
    Fog           fog;
    fog.light         = 0.0;
    fog.transmittance = 1.0;
    if (info.grid_distance <= 0.0) {
        return fog;
    }

    // Each cell contains the fog up to its end.
    const float  place = get_fog_slice(info, distance) - 0.5 / info.grid_size.z;
    const float4 near  = fog_grid.SampleLevel(linear_clamp, float3(uv, place), 0);
    fog.light          = near.rgb;
    fog.transmittance  = near.a;

    // Shadows and lamps are too far away to be missed here.
    const float3 ray = get_fog_ray(uv);
    const float  end = min(distance, info.max_distance / length(ray));
    if (info.density > 0.0 && end > info.grid_distance) {
        const float transmittance = get_height_transmittance(
            info, view.camera_position + ray * info.grid_distance, view.camera_position + ray * end);
        const float3 light =
            view.ambient_luminance
            + view.sun_illuminance * get_phase(info.anisotropy, dot(normalize(ray), view.sun_direction));
        fog.light += light * info.albedo * ((1.0 - transmittance) * fog.transmittance * view.exposure);
        fog.transmittance *= transmittance;
    }

    return fog;
}
