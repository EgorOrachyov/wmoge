#include "fog_sum_cs.generated.hlsl"

#include "fog_light.hlsl"

// Fast lights have no history, so each frame takes the same good samples.
static const uint   FAST_SAMPLE_COUNT                 = 4;
static const float3 FAST_SAMPLES[FAST_SAMPLE_COUNT] = {
    float3(0.25, 0.25, 0.125),
    float3(0.75, 0.75, 0.375),
    float3(0.75, 0.25, 0.625),
    float3(0.25, 0.75, 0.875),
};

float3 add_fast_lights(FogInfo info, uint3 cell, float density) {
    // The history knows the density without noise, and the grid its color.
    const float4 air        = media[cell];
    const float3 scattering = air.rgb / max(air.a, 1e-6) * density;
    float3       light      = 0.0;
    for (uint i = 0; i < FAST_SAMPLE_COUNT; ++i) {
        const float3 place = (float3(cell) + FAST_SAMPLES[i]) / info.grid_size;
        const float3 ray   = get_view_ray(place.xy);
        AirPoint     air_point;
        air_point.distance   = get_fog_distance(info, place.z);
        air_point.position   = get_view().camera_position + ray * air_point.distance;
        air_point.direction  = normalize(ray);
        air_point.size       = air_point.distance * length(ray) / info.grid_size.y * 0.5;
        air_point.anisotropy = emission[cell].a;
        light += scatter_lights(info, air_point, place.xy, true);
    }

    return light * scattering * (get_view().exposure / float(FAST_SAMPLE_COUNT));
}

// Each thread adds up one column.
[numthreads(8, 8, 1)]
void fog_sum_cs(uint2 column : SV_DispatchThreadID) {
    const FogInfo info = fog_info[0];
    const uint3   size = uint3(info.grid_size);
    if (any(column >= size.xy)) {
        return;
    }

    const float ray_length    = length(get_view_ray((float2(column) + 0.5) / info.grid_size.xy));
    float3      light         = 0.0;
    float       transmittance = 1.0;
    float       begin         = 0.0;
    for (uint slice = 0; slice < size.z; ++slice) {
        const uint3 cell    = uint3(column, slice);
        float4      current = source[cell];
        if (light_info[0].fast_light_count > 0 && current.a > 0.0) {
            current.rgb += add_fast_lights(info, cell, current.a);
        }

        // The light of the cell is dimmed by the cell itself.
        const float end       = get_fog_distance(info, float(slice + 1) / info.grid_size.z);
        const float thickness = (end - begin) * ray_length;
        const float passing   = exp(-current.a * thickness);
        const float visible   = current.a * thickness > 1e-4 ? (1.0 - passing) / current.a : thickness;
        light += current.rgb * (visible * transmittance);
        transmittance *= passing;
        begin        = end;
        output[cell] = float4(light, transmittance);
    }
}
