#include "sky_tables_cs.generated.hlsl"

#include "sky.hlsl"

static const uint TRANSMITTANCE_STEPS = 40;
static const uint SCATTERING_STEPS    = 20;
static const uint VIEW_STEPS          = 32;
static const uint DIRECTION_ROWS      = 8; // And as many columns.

// Distance to a step along a ray. Steps are shorter around the lowest point, where the air is dense.
float get_step_end(float lowest, float end, float part) {
    const float place = lerp(-sqrt(lowest), sqrt(end - lowest), part);
    return lowest + place * abs(place);
}

// Light from space through the air to each altitude.
[numthreads(8, 8, 1)]
void transmittance_cs(uint2 pixel : SV_DispatchThreadID) {
    const float2 place = get_transmittance_place(from_texels((float2(pixel) + 0.5) / TRANSMITTANCE_SIZE, TRANSMITTANCE_SIZE));
    const float  end    = get_distance_to_space(place.x, place.y);
    const float  lowest = clamp(-(GROUND_RADIUS + place.x) * place.y, 0.0, end);
    float        begin  = 0.0;
    float3       sum    = 0.0;
    for (uint i = 0; i < TRANSMITTANCE_STEPS; ++i) {
        const float next = get_step_end(lowest, end, float(i + 1) / float(TRANSMITTANCE_STEPS));
        sum += get_air(get_altitude_after(place.x, place.y, (begin + next) * 0.5)).extinction * (next - begin);
        begin = next;
    }

    output[pixel] = float4(exp(-sum), 1.0);
}

// Light that is scattered twice, and the sum of everything that follows from it.
[numthreads(8, 8, 1)]
void scattering_cs(uint2 pixel : SV_DispatchThreadID) {
    const float2 place      = from_texels((float2(pixel) + 0.5) / SCATTERING_SIZE, SCATTERING_SIZE);
    const float  sun_cosine = place.x * 2.0 - 1.0;
    const float  altitude   = clamp(place.y * AIR_HEIGHT, 0.001, AIR_HEIGHT - 0.001);
    const float3 to_sun     = float3(sqrt(max(1.0 - sun_cosine * sun_cosine, 0.0)), sun_cosine, 0.0);
    const float3 ground     = air[0].ground_color;
    float3       second     = 0.0;
    float3       again      = 0.0; // Part of even light that is scattered once more.
    for (uint i = 0; i < DIRECTION_ROWS * DIRECTION_ROWS; ++i) {
        const float  cosine    = 1.0 - 2.0 * (float(i / DIRECTION_ROWS) + 0.5) / float(DIRECTION_ROWS);
        const float  angle     = 2.0 * PI * (float(i % DIRECTION_ROWS) + 0.5) / float(DIRECTION_ROWS);
        const float  side      = sqrt(1.0 - cosine * cosine);
        const float3 direction = float3(side * cos(angle), cosine, side * sin(angle));
        const bool   is_ground = cosine < get_horizon(altitude);
        const float  end =
            is_ground ? get_distance_to_ground(altitude, cosine) : get_distance_to_space(altitude, cosine);
        const float step   = end / float(SCATTERING_STEPS);
        float3      passed = 1.0;
        for (uint j = 0; j < SCATTERING_STEPS; ++j) {
            const float  way    = (float(j) + 0.5) * step;
            const float  height = get_altitude_after(altitude, cosine, way);
            const Air    here   = get_air(height);
            const float3 next   = passed * exp(-here.extinction * step);
            const float3 part   = (passed - next) * (here.rayleigh + here.haze) / max(here.extinction, 1e-9);
            const float  local  = get_cosine_after(altitude, direction, way, to_sun);
            second += part * get_sun_transmittance(height, local) / (4.0 * PI);
            again += part;
            passed = next;
        }

        if (is_ground) {
            const float local = get_cosine_after(altitude, direction, end, to_sun);
            second += passed * get_sun_transmittance(0.0, local) * max(local, 0.0) * ground / PI;
        }
    }

    const float count = float(DIRECTION_ROWS * DIRECTION_ROWS);
    output[pixel]     = float4(second / count / (1.0 - again / count), 1.0);
}

// The sky in all directions around the camera. The sun itself is missing, because the image is too coarse.
[numthreads(8, 8, 1)]
void view_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(float2(pixel) >= SKY_VIEW_SIZE)) {
        return;
    }

    const float  altitude  = constants.altitude;
    const float2 place     = get_sky_view_place(altitude, (float2(pixel) + 0.5) / SKY_VIEW_SIZE);
    const float  side      = sqrt(max(1.0 - place.x * place.x, 0.0));
    const float3 direction = float3(side * place.y, place.x, side * sqrt(max(1.0 - place.y * place.y, 0.0)));
    const float  sun_y     = constants.to_sun.y;
    const float3 to_sun    = float3(sqrt(max(1.0 - sun_y * sun_y, 0.0)), sun_y, 0.0);
    const float2 phases    = get_air_phases(direction, to_sun);
    const bool   is_ground = place.x < get_horizon(altitude);
    const float  end = is_ground ? get_distance_to_ground(altitude, place.x) : get_distance_to_space(altitude, place.x);
    Scattering   result = start_scattering();
    float        begin  = 0.0;
    for (uint i = 0; i < VIEW_STEPS; ++i) {
        const float part = float(i + 1) / float(VIEW_STEPS);
        const float next = end * part * part;
        const float way  = lerp(begin, next, 0.5);
        add_air(
            result,
            get_altitude_after(altitude, place.x, way),
            get_cosine_after(altitude, direction, way, to_sun),
            phases,
            next - begin);
        begin = next;
    }

    if (is_ground) {
        const float local = get_cosine_after(altitude, direction, end, to_sun);
        result.light += result.transmittance * air[0].ground_color
            * (get_sun_transmittance(0.0, local) * max(local, 0.0) / PI + get_multiple_scattering(0.0, local));
    }

    output[pixel] = float4(result.light, 1.0);
}
