#include "lighting_cs.generated.hlsl"

#include "gbuffer.hlsl"
#include "indirect.hlsl"
#include "lights.hlsl"

[numthreads(8, 8, 1)]
void lighting_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (any(pixel >= uint2(view.resolution))) {
        return;
    }

    // The image already contains the exposure.
    const float pixel_depth = depth[pixel];
    if (pixel_depth == 0.0) {
        output[pixel] = float4(view.ambient_luminance * view.exposure, 1.0);
        return;
    }

    float3     light  = gbuffer_light[pixel].rgb;
    const uint object = gbuffer_object[pixel];
    if (get_object_shading(object) != SHADING_MODEL_UNLIT) {
        Surface surface =
            unpack_surface(gbuffer_color[pixel], gbuffer_normal[pixel], gbuffer_surface[pixel], object);
        const float2 uv   = (float2(pixel) + 0.5) * view.pixel_size;
        surface.occlusion = min(surface.occlusion, ambient_occlusion.SampleLevel(linear_clamp, uv, 0));
        const float2     place     = float2(pixel) + 0.5;
        const float3     position  = get_world_position(uv, pixel_depth);
        const float3     to_viewer = normalize(view.camera_position - position);
        const Brdf       brdf      = make_surface_brdf(surface);
        const ProbeLight probes    = get_probe_light(position, surface.normal, get_cell(place, position));
        light += (light_directly(surface, brdf, to_viewer, position, place)
                  + spread_indirectly(surface, brdf, to_viewer, probes))
            * view.exposure;
    }

    output[pixel] = float4(light, 1.0);
}
