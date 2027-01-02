#include "haze_cs.generated.hlsl"

#include "scene.hlsl"
#include "sky.hlsl"

static const uint SIZE = 32;

// Each group sums up the air along 64 rays. Cells contain everything up to their end.
[numthreads(8, 8, 1)]
void haze_cs(uint2 column : SV_DispatchThreadID) {
    const View   view      = get_view();
    const float3 ray       = get_view_ray((float2(column) + 0.5) / float(SIZE));
    const float  stretch   = length(ray);
    const float3 direction = ray / stretch;
    const float  altitude  = clamp(view.camera_position.y * 0.001, 0.001, AIR_HEIGHT * 0.5);
    const float2 phases    = get_air_phases(direction, view.sun_direction);
    Scattering   result    = start_scattering();
    float        begin     = 0.0;
    for (uint i = 0; i < SIZE; ++i) {
        const float part = float(i + 1) / float(SIZE);
        const float next = constants.distance * stretch * part * part;
        const float way  = lerp(begin, next, 0.5);
        add_air(
            result,
            get_altitude_after(altitude, direction.y, way),
            get_cosine_after(altitude, direction, way, view.sun_direction),
            phases,
            next - begin);
        output[uint3(column, i)] = float4(result.light, dot(result.transmittance, 1.0 / 3.0));
        begin                    = next;
    }
}
