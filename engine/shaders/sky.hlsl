// Scattering of sunlight in the air, by Sebastien Hillaire. Lengths are kilometers, and directions are relative to the
// vertical. Light is relative to the light above the air. Shaders that include this file declare `air`,
// `transmittance_table`, `scattering_table` and `linear_clamp`. The CPU repeats a part of it in `sky_light.cpp`.
#pragma once

#include "phase.hlsl"

static const float GROUND_RADIUS    = 6360.0;
static const float AIR_HEIGHT       = 100.0;
static const float AIR_RADIUS       = GROUND_RADIUS + AIR_HEIGHT;
static const float RAYLEIGH_HEIGHT  = 8.0;
static const float HAZE_HEIGHT      = 1.2;
static const float OZONE_MIDDLE     = 25.0;
static const float OZONE_HALF_WIDTH = 15.0;
static const float HALF_SUN_SIZE    = 0.005; // Radians. Softens the shadow of the planet.

struct Air {
    float3 rayleigh;
    float  haze;
    float3 extinction;
};

Air get_air(float altitude) {
    const AirInfo info     = air[0];
    const float   haze     = exp(-altitude / HAZE_HEIGHT);
    const float   ozone    = max(0.0, 1.0 - abs(altitude - OZONE_MIDDLE) / OZONE_HALF_WIDTH);
    Air           result;
    result.rayleigh   = info.rayleigh * exp(-altitude / RAYLEIGH_HEIGHT);
    result.haze       = info.haze_scattering * haze;
    result.extinction = result.rayleigh + (info.haze_scattering + info.haze_absorption) * haze + info.ozone * ozone;
    return result;
}

// The formulas below avoid the difference of two large squares, which floats cannot represent well.
float get_square_above_ground(float altitude) {
    return altitude * (2.0 * GROUND_RADIUS + altitude);
}

// Cosine of the direction toward the horizon.
float get_horizon(float altitude) {
    return -sqrt(get_square_above_ground(altitude)) / (GROUND_RADIUS + altitude);
}

float get_distance_to_ground(float altitude, float cosine) {
    const float along = (GROUND_RADIUS + altitude) * cosine;
    const float below = get_square_above_ground(altitude);
    return below / max(-along + sqrt(max(along * along - below, 0.0)), 1e-6);
}

float get_distance_to_space(float altitude, float cosine) {
    const float along = (GROUND_RADIUS + altitude) * cosine;
    const float above = (AIR_HEIGHT - altitude) * (AIR_RADIUS + GROUND_RADIUS + altitude);
    return max(-along + sqrt(along * along + above), 0.0);
}

// Altitude after a way from a starting point, and the cosine of the angle between a direction and the vertical there.
float get_altitude_after(float altitude, float cosine, float way) {
    const float change = get_square_above_ground(altitude) + way * (2.0 * (GROUND_RADIUS + altitude) * cosine + way);
    return max(change / (sqrt(GROUND_RADIUS * GROUND_RADIUS + change) + GROUND_RADIUS), 0.0);
}

float get_cosine_after(float altitude, float3 direction, float way, float3 other) {
    const float3 place = float3(0.0, GROUND_RADIUS + altitude, 0.0) + direction * way;
    return dot(place, other) / length(place);
}

// Coordinate in the table with the light through the air, by Eric Bruneton.
float2 get_transmittance_uv(float altitude, float cosine) {
    const float horizon  = sqrt(AIR_HEIGHT * (AIR_RADIUS + GROUND_RADIUS));
    const float rho      = sqrt(get_square_above_ground(altitude));
    const float shortest = AIR_HEIGHT - altitude;
    const float longest  = rho + horizon;
    return float2((get_distance_to_space(altitude, cosine) - shortest) / (longest - shortest), rho / horizon);
}

// Inverse of it. The result contains the altitude and the cosine.
float2 get_transmittance_place(float2 uv) {
    const float horizon  = sqrt(AIR_HEIGHT * (AIR_RADIUS + GROUND_RADIUS));
    const float rho      = horizon * uv.y;
    const float radius   = sqrt(rho * rho + GROUND_RADIUS * GROUND_RADIUS);
    const float altitude = rho * rho / (radius + GROUND_RADIUS);
    const float shortest = AIR_HEIGHT - altitude;
    const float way      = shortest + uv.x * (rho + horizon - shortest);
    const float cosine   = way > 0.0 ? (horizon * horizon - rho * rho - way * way) / (2.0 * radius * way) : 1.0;
    return float2(altitude, clamp(cosine, -1.0, 1.0));
}

// Turn a coordinate from edge to edge into one from the first to the last texel, and back.
float2 to_texels(float2 uv, float2 size) {
    return (uv * (size - 1.0) + 0.5) / size;
}

float2 from_texels(float2 uv, float2 size) {
    return saturate((uv * size - 0.5) / (size - 1.0));
}

static const float2 TRANSMITTANCE_SIZE = float2(256.0, 64.0);
static const float  SCATTERING_SIZE    = 32.0;
static const float2 SKY_VIEW_SIZE      = float2(192.0, 108.0);

// Part of the light that arrives from space. Directions below the horizon behave like the horizon.
float3 get_transmittance(float altitude, float cosine) {
    const float2 uv = get_transmittance_uv(altitude, max(cosine, get_horizon(altitude)));
    return transmittance_table.SampleLevel(linear_clamp, to_texels(saturate(uv), TRANSMITTANCE_SIZE), 0).rgb;
}

float3 get_sun_transmittance(float altitude, float cosine) {
    const float horizon = get_horizon(altitude);
    return get_transmittance(altitude, cosine)
        * smoothstep(horizon - HALF_SUN_SIZE, horizon + HALF_SUN_SIZE, cosine);
}

// Light that was scattered more than once. It is the same in all directions.
float3 get_multiple_scattering(float altitude, float sun_cosine) {
    const float2 uv = float2(sun_cosine * 0.5 + 0.5, altitude / AIR_HEIGHT);
    return scattering_table.SampleLevel(linear_clamp, to_texels(saturate(uv), SCATTERING_SIZE), 0).rgb;
}

// Light that the air scatters toward the viewer, and how much of other light it lets through.
struct Scattering {
    float3 light;
    float3 transmittance;
};

Scattering start_scattering() {
    Scattering result;
    result.light         = 0.0;
    result.transmittance = 1.0;
    return result;
}

// Add a piece of the way that is so short that the air is the same everywhere in it.
void add_air(inout Scattering result, float altitude, float sun_cosine, float2 phases, float length) {
    const Air    here  = get_air(altitude);
    const float3 sun   = get_sun_transmittance(altitude, sun_cosine);
    const float3 light = sun * (here.rayleigh * phases.x + here.haze * phases.y)
        + get_multiple_scattering(altitude, sun_cosine) * (here.rayleigh + here.haze);
    const float3 passed = exp(-here.extinction * length);
    result.light += result.transmittance * light * (1.0 - passed) / max(here.extinction, 1e-9);
    result.transmittance *= passed;
}

// Strength of the scattering by molecules and by haze toward the viewer.
float2 get_air_phases(float3 direction, float3 to_sun) {
    const float cosine = dot(direction, to_sun);
    return float2(get_rayleigh_phase(cosine), get_phase(air[0].haze_anisotropy, cosine));
}

// Coordinate in the image of the whole sky. Rows are closer together at the horizon. `azimuth` is the cosine between
// the directions to the viewed point and to the sun, both on the ground.
float2 get_sky_view_uv(float altitude, float cosine, float azimuth) {
    const float horizon = acos(get_horizon(altitude));
    const float angle   = acos(clamp(cosine, -1.0, 1.0));
    const float v       = angle < horizon ? 0.5 - 0.5 * sqrt(saturate(1.0 - angle / horizon))
                                          : 0.5 + 0.5 * sqrt(saturate((angle - horizon) / (PI - horizon)));
    return to_texels(float2(sqrt(saturate(0.5 - 0.5 * azimuth)), v), SKY_VIEW_SIZE);
}

// Altitude of a camera in the tables.
float get_altitude(float3 camera) {
    return clamp(camera.y * 0.001, 0.001, AIR_HEIGHT * 0.5);
}

// Inverse of `get_sky_view_uv`. The result contains the cosine of the vertical angle and that of the azimuth.
float2 get_sky_view_place(float altitude, float2 uv) {
    const float2 place   = from_texels(uv, SKY_VIEW_SIZE);
    const float  horizon = acos(get_horizon(altitude));
    const float  way     = abs(place.y * 2.0 - 1.0);
    const float  angle   = place.y < 0.5 ? horizon * (1.0 - way * way) : horizon + (PI - horizon) * way * way;
    return float2(cos(angle), 1.0 - 2.0 * place.x * place.x);
}
